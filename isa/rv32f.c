#include "rv32f.h"

#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "isa_registry.h"

#define OP_LOAD_FP 0x07
#define OP_STORE_FP 0x27
#define OP_FMADD 0x43
#define OP_FMSUB 0x47
#define OP_FNMSUB 0x4B
#define OP_FNMADD 0x4F
#define OP_FP 0x53

#define SIGN_BIT 0x80000000u
#define CANONICAL_NAN 0x7FC00000u /* the only NaN arithmetic may produce */

/*
 * FP registers hold raw bit patterns (uint32_t). Arithmetic converts them to
 * host floats with memcpy (not pointer casts, which would break C's aliasing
 * rules) and runs on the host FPU, which is IEEE 754 compliant: every basic
 * operation is correctly rounded in the current rounding mode and raises
 * the five exception flags. So each operation is:
 *
 *   1. set the host rounding mode to the instruction's rm, clear host flags
 *   2. do the operation in float (sqrtf/fmaf for square root and FMA)
 *   3. read the host flags back as fflags, restore round-to-nearest
 *   4. replace any NaN result with the canonical NaN 0x7fc00000
 *
 * The one rounding mode C cannot select is RMM (round to nearest, ties to
 * max magnitude); see round_ties_away() for how it is derived.
 */

static float as_float(uint32_t bits) {
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

static uint32_t as_bits(float f) {
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    return bits;
}

static bool is_nan(uint32_t b) {
    return (b & 0x7F800000) == 0x7F800000 && (b & 0x007FFFFF) != 0;
}

/* A signalling NaN has the top fraction bit clear. */
static bool is_snan(uint32_t b) { return is_nan(b) && !(b & 0x00400000); }

/* ------------------------------------------------------------------ */
/* Host FPU control                                                   */
/* ------------------------------------------------------------------ */

static int host_rounding(uint32_t rm) {
    switch (rm) {
        case RM_RTZ:
            return FE_TOWARDZERO;
        case RM_RDN:
            return FE_DOWNWARD;
        case RM_RUP:
            return FE_UPWARD;
        default: /* RNE, and RMM before its tie fix-up */
            return FE_TONEAREST;
    }
}

static uint32_t host_flags(void) {
    int e = fetestexcept(FE_ALL_EXCEPT);
    uint32_t flags = 0;
    if (e & FE_INEXACT) flags |= FFLAGS_NX;
    if (e & FE_UNDERFLOW) flags |= FFLAGS_UF;
    if (e & FE_OVERFLOW) flags |= FFLAGS_OF;
    if (e & FE_DIVBYZERO) flags |= FFLAGS_DZ;
    if (e & FE_INVALID) flags |= FFLAGS_NV;
    return flags;
}

typedef enum { FOP_ADD, FOP_SUB, FOP_MUL, FOP_DIV, FOP_SQRT, FOP_FMA } FpOp;

/* volatile stops the compiler from folding the operation at compile time or
 * moving it across the fesetround()/fetestexcept() calls around it. */
static float host_float_op(FpOp op, float a, float b, float c) {
    volatile float va = a, vb = b, vc = c, r;
    switch (op) {
        case FOP_ADD:
            r = va + vb;
            break;
        case FOP_SUB:
            r = va - vb;
            break;
        case FOP_MUL:
            r = va * vb;
            break;
        case FOP_DIV:
            r = va / vb;
            break;
        case FOP_SQRT:
            r = sqrtf(va);
            break;
        default:
            r = fmaf(va, vb, vc);
            break;
    }
    return r;
}

/* The same operation in double precision, and whether that is exact. */
static double host_double_op(FpOp op, float a, float b, float c, bool* exact) {
    feclearexcept(FE_ALL_EXCEPT);
    volatile double va = a, vb = b, vc = c, r;
    switch (op) {
        case FOP_ADD:
            r = va + vb;
            break;
        case FOP_SUB:
            r = va - vb;
            break;
        case FOP_MUL:
            r = va * vb;
            break;
        case FOP_DIV:
            r = va / vb;
            break;
        case FOP_SQRT:
            r = sqrt(va);
            break;
        default:
            r = fma(va, vb, vc);
            break;
    }
    *exact = !fetestexcept(FE_INEXACT);
    return r;
}

/* RMM differs from RNE only when the exact result lies exactly halfway
 * between two floats: RNE then picks the one with an even last bit, RMM the
 * one further from zero. A halfway value needs just 25 significant bits, so
 * whenever the exact result is a tie it is also exactly representable as a
 * double -- if the double computation was inexact, it cannot be a tie and
 * RNE's answer stands. */
static float round_ties_away(float rne, double exact, bool exact_known) {
    if (!exact_known || !isfinite(rne) || (double)rne == exact) return rne;
    float other = nextafterf(rne, exact > (double)rne ? INFINITY : -INFINITY);
    double midpoint = ((double)rne + (double)other) / 2;
    if (!isfinite(other) || exact != midpoint) return rne;
    return fabsf(other) > fabsf(rne) ? other : rne;
}

/* add/sub/mul/div/sqrt/fma on raw bit patterns, rounding with rm. */
static uint32_t fp_arith(FpOp op, uint32_t a_bits, uint32_t b_bits,
                         uint32_t c_bits, uint32_t rm, uint32_t* fflags) {
    float a = as_float(a_bits), b = as_float(b_bits), c = as_float(c_bits);

    feclearexcept(FE_ALL_EXCEPT);
    fesetround(host_rounding(rm));
    float r = host_float_op(op, a, b, c);
    uint32_t flags = host_flags();
    fesetround(FE_TONEAREST);

    if (rm == RM_RMM && (flags & FFLAGS_NX)) {
        bool exact_known;
        double exact = host_double_op(op, a, b, c, &exact_known);
        r = round_ties_away(r, exact, exact_known);
    }
    /* RISC-V requires invalid for inf * 0 even when the addend is a quiet
     * NaN (IEEE leaves that case to the implementation). */
    if (op == FOP_FMA && ((isinf(a) && b == 0) || (a == 0 && isinf(b)))) {
        flags |= FFLAGS_NV;
    }

    *fflags |= flags;
    uint32_t bits = as_bits(r);
    return is_nan(bits) ? CANONICAL_NAN : bits;
}

/* ------------------------------------------------------------------ */
/* Arithmetic and fused multiply-add                                  */
/* ------------------------------------------------------------------ */

static void exec_fadd(ExecCtx* x) {
    x->result = fp_arith(FOP_ADD, x->src1, x->src2, 0, x->rm, &x->fflags);
}
static void exec_fsub(ExecCtx* x) {
    x->result = fp_arith(FOP_SUB, x->src1, x->src2, 0, x->rm, &x->fflags);
}
static void exec_fmul(ExecCtx* x) {
    x->result = fp_arith(FOP_MUL, x->src1, x->src2, 0, x->rm, &x->fflags);
}
static void exec_fdiv(ExecCtx* x) {
    x->result = fp_arith(FOP_DIV, x->src1, x->src2, 0, x->rm, &x->fflags);
}
static void exec_fsqrt(ExecCtx* x) {
    x->result = fp_arith(FOP_SQRT, x->src1, 0, 0, x->rm, &x->fflags);
}

/* One rounding for the whole a*b+c. The negated forms flip sign bits of the
 * inputs, which (like IEEE negation) never raises a flag:
 *   fmadd  =  a*b + c      fmsub  =  a*b - c
 *   fnmsub = -a*b + c      fnmadd = -a*b - c */
static void exec_fmadd(ExecCtx* x) {
    x->result = fp_arith(FOP_FMA, x->src1, x->src2, x->src3, x->rm, &x->fflags);
}
static void exec_fmsub(ExecCtx* x) {
    x->result = fp_arith(FOP_FMA, x->src1, x->src2, x->src3 ^ SIGN_BIT, x->rm,
                         &x->fflags);
}
static void exec_fnmsub(ExecCtx* x) {
    x->result = fp_arith(FOP_FMA, x->src1 ^ SIGN_BIT, x->src2, x->src3, x->rm,
                         &x->fflags);
}
static void exec_fnmadd(ExecCtx* x) {
    x->result = fp_arith(FOP_FMA, x->src1 ^ SIGN_BIT, x->src2,
                         x->src3 ^ SIGN_BIT, x->rm, &x->fflags);
}

/* ------------------------------------------------------------------ */
/* Sign injection, min/max, comparisons, classification               */
/* ------------------------------------------------------------------ */

/* Bit manipulation only: no flags, NaN payloads pass through unchanged. */
static void exec_fsgnj(ExecCtx* x) {
    x->result = (x->src1 & ~SIGN_BIT) | (x->src2 & SIGN_BIT);
}
static void exec_fsgnjn(ExecCtx* x) {
    x->result = (x->src1 & ~SIGN_BIT) | (~x->src2 & SIGN_BIT);
}
static void exec_fsgnjx(ExecCtx* x) {
    x->result = x->src1 ^ (x->src2 & SIGN_BIT);
}

/* IEEE 754-2019 minimumNumber/maximumNumber: a NaN operand is ignored
 * (canonical NaN only if both are NaN), -0.0 counts as less than +0.0, and
 * a signalling NaN input raises invalid. */
static uint32_t fp_minmax(uint32_t a, uint32_t b, bool want_max,
                          uint32_t* fflags) {
    if (is_snan(a) || is_snan(b)) *fflags |= FFLAGS_NV;
    if (is_nan(a) && is_nan(b)) return CANONICAL_NAN;
    if (is_nan(a)) return b;
    if (is_nan(b)) return a;
    float fa = as_float(a), fb = as_float(b);
    if (fa == fb) {
        /* equal values, but +0.0 and -0.0 still differ: min prefers the
         * negative one, max the positive one */
        bool a_negative = (a & SIGN_BIT) != 0;
        return (a_negative != want_max) ? a : b;
    }
    return ((fa < fb) != want_max) ? a : b;
}

static void exec_fmin(ExecCtx* x) {
    x->result = fp_minmax(x->src1, x->src2, false, &x->fflags);
}
static void exec_fmax(ExecCtx* x) {
    x->result = fp_minmax(x->src1, x->src2, true, &x->fflags);
}

/* feq is a quiet comparison (invalid only for signalling NaNs); flt and fle
 * signal invalid for any NaN. Comparisons with a NaN are false. */
static void exec_feq(ExecCtx* x) {
    if (is_snan(x->src1) || is_snan(x->src2)) x->fflags |= FFLAGS_NV;
    x->result = !is_nan(x->src1) && !is_nan(x->src2) &&
                as_float(x->src1) == as_float(x->src2);
}
static void exec_flt(ExecCtx* x) {
    if (is_nan(x->src1) || is_nan(x->src2)) {
        x->fflags |= FFLAGS_NV;
        x->result = 0;
        return;
    }
    x->result = as_float(x->src1) < as_float(x->src2);
}
static void exec_fle(ExecCtx* x) {
    if (is_nan(x->src1) || is_nan(x->src2)) {
        x->fflags |= FFLAGS_NV;
        x->result = 0;
        return;
    }
    x->result = as_float(x->src1) <= as_float(x->src2);
}

/* fclass sets exactly one of ten bits:
 *   0 -inf  1 -normal  2 -subnormal  3 -0  4 +0  5 +subnormal  6 +normal
 *   7 +inf  8 signalling NaN  9 quiet NaN */
static void exec_fclass(ExecCtx* x) {
    uint32_t b = x->src1;
    bool negative = (b & SIGN_BIT) != 0;
    uint32_t exponent = (b >> 23) & 0xFF, fraction = b & 0x7FFFFF;
    int bit;
    if (exponent == 0xFF) {
        if (fraction == 0) {
            bit = negative ? 0 : 7;
        } else {
            bit = (fraction & 0x400000) ? 9 : 8;
        }
    } else if (exponent == 0) {
        if (fraction == 0) {
            bit = negative ? 3 : 4;
        } else {
            bit = negative ? 2 : 5;
        }
    } else {
        bit = negative ? 1 : 6;
    }
    x->result = 1u << bit;
}

/* ------------------------------------------------------------------ */
/* Conversions and moves                                              */
/* ------------------------------------------------------------------ */

/* float -> int32/uint32. Rounds to an integer with rm (exact in double),
 * then saturates: out-of-range values and infinities clamp to the nearest
 * limit and NaN gives the maximum, all raising invalid. Otherwise inexact
 * is raised if rounding changed the value. */
static uint32_t fp_to_int(uint32_t bits, bool to_unsigned, uint32_t rm,
                          uint32_t* fflags) {
    if (is_nan(bits)) {
        *fflags |= FFLAGS_NV;
        return to_unsigned ? UINT32_MAX : (uint32_t)INT32_MAX;
    }
    double v = as_float(bits); /* every float is exactly a double */
    double r;
    switch (rm) {
        case RM_RTZ:
            r = trunc(v);
            break;
        case RM_RDN:
            r = floor(v);
            break;
        case RM_RUP:
            r = ceil(v);
            break;
        case RM_RMM:
            r = round(v); /* C's round() breaks ties away from zero */
            break;
        default:
            r = nearbyint(v); /* current host mode: nearest, ties to even */
            break;
    }
    double lowest = to_unsigned ? 0.0 : -2147483648.0;
    double highest = to_unsigned ? 4294967295.0 : 2147483647.0;
    if (r < lowest) {
        *fflags |= FFLAGS_NV;
        return to_unsigned ? 0 : (uint32_t)INT32_MIN;
    }
    if (r > highest) {
        *fflags |= FFLAGS_NV;
        return to_unsigned ? UINT32_MAX : (uint32_t)INT32_MAX;
    }
    if (r != v) *fflags |= FFLAGS_NX;
    return to_unsigned ? (uint32_t)r : (uint32_t)(int32_t)r;
}

/* int32/uint32 -> float. The integer is exact as a double; converting that
 * double to float under rm is then a single correct rounding. */
static uint32_t int_to_fp(uint32_t value, bool from_unsigned, uint32_t rm,
                          uint32_t* fflags) {
    double exact = from_unsigned ? (double)value : (double)(int32_t)value;
    feclearexcept(FE_ALL_EXCEPT);
    fesetround(host_rounding(rm));
    volatile double v = exact;
    volatile float r = (float)v;
    uint32_t flags = host_flags();
    fesetround(FE_TONEAREST);
    float result = r;
    if (rm == RM_RMM && (flags & FFLAGS_NX)) {
        result = round_ties_away(result, exact, true);
    }
    *fflags |= flags;
    return as_bits(result);
}

static void exec_fcvt_w_s(ExecCtx* x) {
    x->result = fp_to_int(x->src1, false, x->rm, &x->fflags);
}
static void exec_fcvt_wu_s(ExecCtx* x) {
    x->result = fp_to_int(x->src1, true, x->rm, &x->fflags);
}
static void exec_fcvt_s_w(ExecCtx* x) {
    x->result = int_to_fp(x->src1, false, x->rm, &x->fflags);
}
static void exec_fcvt_s_wu(ExecCtx* x) {
    x->result = int_to_fp(x->src1, true, x->rm, &x->fflags);
}

/* fmv.x.w / fmv.w.x copy the 32 bits unchanged between register files; the
 * operand classes in the table make the engine read/write the right file. */
static void exec_fmv(ExecCtx* x) { x->result = x->src1; }

/* flw/fsw: same address arithmetic as lw/sw */
static void exec_fp_load(ExecCtx* x) { x->addr = x->src1 + (uint32_t)x->imm; }
static void exec_fp_store(ExecCtx* x) {
    x->addr = x->src1 + (uint32_t)x->imm;
    x->store_value = x->src2;
}

/* ------------------------------------------------------------------ */
/* Registration                                                       */
/* ------------------------------------------------------------------ */

/* Operand register files, as {rd, rs1, rs2, rs3} */
#define FFF .rd_class = REG_FP, .rs1_class = REG_FP, .rs2_class = REG_FP
#define FFFF FFF, .rs3_class = REG_FP
#define FF_ .rd_class = REG_FP, .rs1_class = REG_FP
#define XFF .rd_class = REG_INT, .rs1_class = REG_FP, .rs2_class = REG_FP
#define XF_ .rd_class = REG_INT, .rs1_class = REG_FP
#define FX_ .rd_class = REG_FP, .rs1_class = REG_INT

// clang-format off
static const InstructionHandler rv32f[] = {
    /* mnemonic, opcode, funct3, funct7, format, execute, compute, ... */
    {"flw", OP_LOAD_FP,  0x2, ANY, FMT_I_LOAD, NULL, exec_fp_load,
     .rd_class = REG_FP, .rs1_class = REG_INT, .mem = MEM_LOAD, .mem_bytes = 4},
    {"fsw", OP_STORE_FP, 0x2, ANY, FMT_S, NULL, exec_fp_store,
     .rs1_class = REG_INT, .rs2_class = REG_FP, .mem = MEM_STORE, .mem_bytes = 4},

    {"fadd.s",  OP_FP, ANY, 0x00, FMT_R,  NULL, exec_fadd,  FFF, .has_rm = true, .unit = UNIT_FP_ADD},
    {"fsub.s",  OP_FP, ANY, 0x04, FMT_R,  NULL, exec_fsub,  FFF, .has_rm = true, .unit = UNIT_FP_ADD},
    {"fmul.s",  OP_FP, ANY, 0x08, FMT_R,  NULL, exec_fmul,  FFF, .has_rm = true, .unit = UNIT_MUL},
    {"fdiv.s",  OP_FP, ANY, 0x0C, FMT_R,  NULL, exec_fdiv,  FFF, .has_rm = true, .unit = UNIT_DIV},
    {"fsqrt.s", OP_FP, ANY, 0x2C, FMT_R2, NULL, exec_fsqrt, FF_, .has_rm = true, .unit = UNIT_DIV,
     .match_rs2 = true, .rs2 = 0},

    {"fmadd.s",  OP_FMADD,  ANY, ANY, FMT_R4, NULL, exec_fmadd,  FFFF, .has_rm = true, .unit = UNIT_MUL},
    {"fmsub.s",  OP_FMSUB,  ANY, ANY, FMT_R4, NULL, exec_fmsub,  FFFF, .has_rm = true, .unit = UNIT_MUL},
    {"fnmsub.s", OP_FNMSUB, ANY, ANY, FMT_R4, NULL, exec_fnmsub, FFFF, .has_rm = true, .unit = UNIT_MUL},
    {"fnmadd.s", OP_FNMADD, ANY, ANY, FMT_R4, NULL, exec_fnmadd, FFFF, .has_rm = true, .unit = UNIT_MUL},

    {"fsgnj.s",  OP_FP, 0x0, 0x10, FMT_R, NULL, exec_fsgnj,  FFF},
    {"fsgnjn.s", OP_FP, 0x1, 0x10, FMT_R, NULL, exec_fsgnjn, FFF},
    {"fsgnjx.s", OP_FP, 0x2, 0x10, FMT_R, NULL, exec_fsgnjx, FFF},
    {"fmin.s",   OP_FP, 0x0, 0x14, FMT_R, NULL, exec_fmin,   FFF, .unit = UNIT_FP_ADD},
    {"fmax.s",   OP_FP, 0x1, 0x14, FMT_R, NULL, exec_fmax,   FFF, .unit = UNIT_FP_ADD},

    {"feq.s", OP_FP, 0x2, 0x50, FMT_R, NULL, exec_feq, XFF, .unit = UNIT_FP_ADD},
    {"flt.s", OP_FP, 0x1, 0x50, FMT_R, NULL, exec_flt, XFF, .unit = UNIT_FP_ADD},
    {"fle.s", OP_FP, 0x0, 0x50, FMT_R, NULL, exec_fle, XFF, .unit = UNIT_FP_ADD},
    {"fclass.s", OP_FP, 0x1, 0x70, FMT_R2, NULL, exec_fclass, XF_,
     .match_rs2 = true, .rs2 = 0},

    {"fcvt.w.s",  OP_FP, ANY, 0x60, FMT_R2, NULL, exec_fcvt_w_s,  XF_, .has_rm = true,
     .unit = UNIT_FP_ADD, .match_rs2 = true, .rs2 = 0},
    {"fcvt.wu.s", OP_FP, ANY, 0x60, FMT_R2, NULL, exec_fcvt_wu_s, XF_, .has_rm = true,
     .unit = UNIT_FP_ADD, .match_rs2 = true, .rs2 = 1},
    {"fcvt.s.w",  OP_FP, ANY, 0x68, FMT_R2, NULL, exec_fcvt_s_w,  FX_, .has_rm = true,
     .unit = UNIT_FP_ADD, .match_rs2 = true, .rs2 = 0},
    {"fcvt.s.wu", OP_FP, ANY, 0x68, FMT_R2, NULL, exec_fcvt_s_wu, FX_, .has_rm = true,
     .unit = UNIT_FP_ADD, .match_rs2 = true, .rs2 = 1},

    {"fmv.x.w", OP_FP, 0x0, 0x70, FMT_R2, NULL, exec_fmv, XF_, .match_rs2 = true, .rs2 = 0},
    {"fmv.w.x", OP_FP, 0x0, 0x78, FMT_R2, NULL, exec_fmv, FX_, .match_rs2 = true, .rs2 = 0},
    /* older names for the same two encodings, still accepted by RARS/GNU */
    {"fmv.x.s", OP_FP, 0x0, 0x70, FMT_R2, NULL, exec_fmv, XF_, .match_rs2 = true, .rs2 = 0},
    {"fmv.s.x", OP_FP, 0x0, 0x78, FMT_R2, NULL, exec_fmv, FX_, .match_rs2 = true, .rs2 = 0},
};
// clang-format on

void register_rv32f(void) {
    for (unsigned i = 0; i < sizeof(rv32f) / sizeof(rv32f[0]); i++) {
        register_instruction(rv32f[i]);
    }
}
