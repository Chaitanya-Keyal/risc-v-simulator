#include "rv32f.h"
#include "isa_registry.h"

#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/*
 * RV32F on top of the host's IEEE 754 hardware.
 *
 * The register file holds raw bit patterns (uint32_t). A value only
 * becomes a C `float` for the duration of an arithmetic operation, via
 * memcpy (never a pointer cast: that would break strict aliasing).
 *
 * Arithmetic (add/sub/mul/div/sqrt/fma, int->float) runs on the host FPU
 * with the rounding mode set through <fenv.h>, and the host's exception
 * flags are translated into fcsr.fflags. That gives correctly rounded
 * results and exact flags, including subnormals and underflow (x86 SSE,
 * like RISC-V, detects tininess after rounding).
 *
 * Everything where RISC-V's rules differ from what C/the host does is
 * done by hand on the bits:
 *   - NaN results are always the canonical NaN 0x7fc00000 (x86 would
 *     produce 0xffc00000; C makes no promise at all).
 *   - fmin/fmax: a NaN operand is ignored if the other is a number;
 *     -0 < +0; signalling NaNs raise NV.
 *   - feq is quiet (NV only for signalling NaNs); flt/fle signal NV for
 *     any NaN.
 *   - float->int conversions saturate and raise NV when out of range or
 *     NaN (C's cast is undefined behaviour there).
 *   - fsgnj*, fmv, fclass, flw/fsw never touch a float at all.
 *   - Round-to-nearest-max-magnitude (RMM) has no <fenv.h> equivalent.
 *     It only differs from round-to-nearest-even when the exact result
 *     lies exactly halfway between two floats; see round_ties_away().
 *   - inf * 0 in a fused multiply-add raises NV even when the addend is a
 *     quiet NaN (IEEE leaves that case to the implementation; RISC-V
 *     requires it).
 *
 * Rounding mode: the instruction's rm field (funct3), or fcsr.frm when
 * rm = 7 (dyn). rm values 5 and 6, or dyn with an invalid frm, make the
 * instruction illegal.
 */

#define OP_LOAD_FP  0x07
#define OP_STORE_FP 0x27
#define OP_FP       0x53
#define OP_FMADD    0x43
#define OP_FMSUB    0x47
#define OP_FNMSUB   0x4B
#define OP_FNMADD   0x4F

#define CANONICAL_NAN 0x7fc00000u
#define SIGN_BIT      0x80000000u

/* ------------------------------------------------------------------ */
/* Bit patterns                                                       */
/* ------------------------------------------------------------------ */

static inline float f_of(uint32_t bits) { float f; memcpy(&f, &bits, sizeof f); return f; }
static inline uint32_t bits_of(float f) { uint32_t b; memcpy(&b, &f, sizeof b); return b; }

static inline int is_nan_bits(uint32_t b)  { return (b & 0x7f800000u) == 0x7f800000u && (b & 0x007fffffu) != 0; }
static inline int is_snan_bits(uint32_t b) { return is_nan_bits(b) && (b & 0x00400000u) == 0; }

/* ------------------------------------------------------------------ */
/* Faults                                                             */
/* ------------------------------------------------------------------ */

static void mem_fault(CPUState *c, uint32_t addr, const char *what) {
    c->status = CPU_MEM_FAULT;
    c->fault_addr = addr;
    snprintf(c->fault_msg, sizeof(c->fault_msg), "%s out of bounds at address 0x%08x", what, addr);
}

/* ------------------------------------------------------------------ */
/* Rounding modes and exception flags                                 */
/* ------------------------------------------------------------------ */

/* The rounding mode instruction `i` asks for: its rm field, or fcsr.frm
 * when that field says "dyn". Returns 0, having made the instruction
 * illegal, if that is one of the reserved encodings (5, 6, or 7 in frm). */
static int rounding_mode(CPUState *c, const DecodedInstr *i, uint32_t *rm) {
    uint32_t mode = (i->funct3 == RM_DYN) ? cpu_frm(c) : i->funct3;
    if (mode > RM_RMM) {
        c->status = CPU_ILLEGAL_INSTRUCTION;
        c->fault_addr = c->pc;
        snprintf(c->fault_msg, sizeof(c->fault_msg),
                 "invalid rounding mode %u in instruction 0x%08x at pc=0x%08x", mode, i->raw, c->pc);
        return 0;
    }
    *rm = mode;
    return 1;
}

/* The <fenv.h> mode for a RISC-V one. RMM is rounded as RNE first and
 * corrected afterwards (round_ties_away). */
static int host_rounding(uint32_t rm) {
    switch (rm) {
        case RM_RTZ: return FE_TOWARDZERO;
        case RM_RDN: return FE_DOWNWARD;
        case RM_RUP: return FE_UPWARD;
        default:     return FE_TONEAREST;
    }
}

/* The exceptions the host FPU has raised since feclearexcept(), as fflags. */
static uint32_t host_flags(void) {
    int raised = fetestexcept(FE_ALL_EXCEPT);
    uint32_t flags = 0;
    if (raised & FE_INEXACT)   flags |= FFLAG_NX;
    if (raised & FE_UNDERFLOW) flags |= FFLAG_UF;
    if (raised & FE_OVERFLOW)  flags |= FFLAG_OF;
    if (raised & FE_DIVBYZERO) flags |= FFLAG_DZ;
    if (raised & FE_INVALID)   flags |= FFLAG_NV;
    return flags;
}

/* ------------------------------------------------------------------ */
/* Arithmetic on the host FPU                                         */
/* ------------------------------------------------------------------ */

typedef enum { FOP_ADD, FOP_SUB, FOP_MUL, FOP_DIV, FOP_SQRT, FOP_FMA } FpOp;

/* One operation in single precision, rounded by the host's current mode.
 * `volatile` keeps the compiler from folding it at compile time or moving
 * it across the fesetround() / fetestexcept() calls around it. */
static float host_float_op(FpOp op, float a, float b, float c) {
    volatile float va = a, vb = b, vc = c, r = 0.0f;
    switch (op) {
        case FOP_ADD:  r = va + vb;          break;
        case FOP_SUB:  r = va - vb;          break;
        case FOP_MUL:  r = va * vb;          break;
        case FOP_DIV:  r = va / vb;          break;
        case FOP_SQRT: r = sqrtf(va);        break;
        case FOP_FMA:  r = fmaf(va, vb, vc); break;
    }
    return r;
}

/* The same operation in double precision; *exact says whether that result
 * is the exact one (no rounding happened). */
static double host_double_op(FpOp op, float a, float b, float c, int *exact) {
    volatile double va = a, vb = b, vc = c, r = 0.0;
    feclearexcept(FE_ALL_EXCEPT);
    switch (op) {
        case FOP_ADD:  r = va + vb;         break;
        case FOP_SUB:  r = va - vb;         break;
        case FOP_MUL:  r = va * vb;         break;
        case FOP_DIV:  r = va / vb;         break;
        case FOP_SQRT: r = sqrt(va);        break;
        case FOP_FMA:  r = fma(va, vb, vc); break;
    }
    *exact = !fetestexcept(FE_INEXACT);
    return r;
}

/* RMM from RNE. The two differ only when the exact result lies exactly
 * halfway between two floats: RNE then picks the one whose last bit is
 * even, RMM the one further from zero. `rne` is the RNE result and `exact`
 * the exact one. (A halfway value has 25 significant bits, so it always
 * fits a double exactly: a double result that had to be rounded is never
 * a tie, and the caller does not call this for it.) */
static float round_ties_away(float rne, double exact) {
    if (!isfinite(rne) || (double)rne == exact) return rne;
    float other = nextafterf(rne, exact > (double)rne ? INFINITY : -INFINITY);
    if (!isfinite(other)) return rne;
    double halfway = ((double)rne + (double)other) / 2.0;
    if (exact != halfway) return rne;
    return fabsf(other) > fabsf(rne) ? other : rne;
}

/* add / sub / mul / div / sqrt / fma on bit patterns, rounded with rm.
 * ORs the exceptions it raises into *flags. */
static uint32_t fp_arith(FpOp op, uint32_t a_bits, uint32_t b_bits, uint32_t c_bits, uint32_t rm,
                         uint32_t *flags) {
    float a = f_of(a_bits), b = f_of(b_bits), c = f_of(c_bits);

    feclearexcept(FE_ALL_EXCEPT);
    fesetround(host_rounding(rm));
    float r = host_float_op(op, a, b, c);
    uint32_t raised = host_flags();
    fesetround(FE_TONEAREST);

    /* An exact result needs no rounding, so only an inexact one can be a tie. */
    if (rm == RM_RMM && (raised & FFLAG_NX)) {
        int exact_known;
        double exact = host_double_op(op, a, b, c, &exact_known);
        if (exact_known) r = round_ties_away(r, exact);
    }

    /* inf * 0 is invalid even when the addend is a quiet NaN. IEEE 754
     * leaves that case to the implementation (x86 raises nothing). */
    if (op == FOP_FMA && ((isinf(a) && b == 0.0f) || (a == 0.0f && isinf(b)))) {
        raised |= FFLAG_NV;
    }

    *flags |= raised;
    uint32_t bits = bits_of(r);
    return is_nan_bits(bits) ? CANONICAL_NAN : bits;
}

/* ------------------------------------------------------------------ */
/* Conversions                                                        */
/* ------------------------------------------------------------------ */

/* float -> int32 / uint32. Rounds to an integral value with rm (in double,
 * where every float is exact), then saturates: an out-of-range value or an
 * infinity gives the nearest limit and a NaN the largest value, all raising
 * NV. Otherwise NX is raised if the rounding changed the value. */
static uint32_t fp_to_int(uint32_t bits, int to_unsigned, uint32_t rm, uint32_t *flags) {
    const double lowest  = to_unsigned ? 0.0 : -2147483648.0;
    const double highest = to_unsigned ? 4294967295.0 : 2147483647.0;
    const uint32_t min_result = to_unsigned ? 0 : (uint32_t)INT32_MIN;
    const uint32_t max_result = to_unsigned ? UINT32_MAX : (uint32_t)INT32_MAX;

    if (is_nan_bits(bits)) {
        *flags |= FFLAG_NV;
        return max_result;
    }

    double value = f_of(bits);
    double rounded;
    switch (rm) {
        case RM_RTZ: rounded = trunc(value);     break;
        case RM_RDN: rounded = floor(value);     break;
        case RM_RUP: rounded = ceil(value);      break;
        case RM_RMM: rounded = round(value);     break; /* ties away from zero */
        default:     rounded = nearbyint(value); break; /* host mode: ties to even */
    }

    if (rounded < lowest) {
        *flags |= FFLAG_NV;
        return min_result;
    }
    if (rounded > highest) {
        *flags |= FFLAG_NV;
        return max_result;
    }
    if (rounded != value) *flags |= FFLAG_NX;
    return to_unsigned ? (uint32_t)rounded : (uint32_t)(int32_t)rounded;
}

/* int32 / uint32 -> float. The integer is exact as a double, and narrowing
 * that double to a float under rm is one correct rounding. */
static uint32_t int_to_fp(uint32_t value, int from_unsigned, uint32_t rm, uint32_t *flags) {
    double exact = from_unsigned ? (double)value : (double)(int32_t)value;

    feclearexcept(FE_ALL_EXCEPT);
    fesetround(host_rounding(rm));
    volatile double wide = exact;
    volatile float narrow = (float)wide;
    uint32_t raised = host_flags();
    fesetround(FE_TONEAREST);

    float r = narrow;
    if (rm == RM_RMM && (raised & FFLAG_NX)) r = round_ties_away(r, exact);
    *flags |= raised;
    return bits_of(r);
}

/* ------------------------------------------------------------------ */
/* Handlers                                                           */
/* ------------------------------------------------------------------ */

/* Read an f register inside a handler: FREG(i->rs1). */
#define FREG(i)  cpu_read_freg(c, (int)(i))

/* ---- loads / stores: raw 32-bit moves ---- */

static void exec_flw(CPUState *c, Memory *m, DecodedInstr *i) {
    uint32_t addr = cpu_read_reg(c, i->rs1) + (uint32_t)i->imm;
    uint32_t v;
    if (memory_read_word(m, addr, &v) != MEM_OK) { mem_fault(c, addr, "flw"); return; }
    cpu_write_freg(c, i->rd, v);
}

static void exec_fsw(CPUState *c, Memory *m, DecodedInstr *i) {
    uint32_t addr = cpu_read_reg(c, i->rs1) + (uint32_t)i->imm;
    if (memory_write_word(m, addr, FREG(i->rs2)) != MEM_OK) mem_fault(c, addr, "fsw");
}

/* ---- arithmetic ---- */

/* fd = op(a, b, addend), rounded with the instruction's rounding mode. */
static void arith(CPUState *c, DecodedInstr *i, FpOp op, uint32_t a, uint32_t b, uint32_t addend) {
    uint32_t rm, flags = 0;
    if (!rounding_mode(c, i, &rm)) return;
    uint32_t result = fp_arith(op, a, b, addend, rm, &flags);
    cpu_raise_fflags(c, flags);
    cpu_write_freg(c, i->rd, result);
}

static void exec_fadd(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_ADD, FREG(i->rs1), FREG(i->rs2), 0);
}
static void exec_fsub(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_SUB, FREG(i->rs1), FREG(i->rs2), 0);
}
static void exec_fmul(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_MUL, FREG(i->rs1), FREG(i->rs2), 0);
}
static void exec_fdiv(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_DIV, FREG(i->rs1), FREG(i->rs2), 0);
}
static void exec_fsqrt(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_SQRT, FREG(i->rs1), 0, 0);
}

/* Fused multiply-add family: one rounding of (+-rs1 * rs2) +- rs3.
 * Negating = flipping the sign bit, which never signals.
 *   fmadd  =  rs1*rs2 + rs3      fmsub  =  rs1*rs2 - rs3
 *   fnmsub = -rs1*rs2 + rs3      fnmadd = -rs1*rs2 - rs3 */
static void exec_fmadd(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_FMA, FREG(i->rs1), FREG(i->rs2), FREG(i->rs3));
}
static void exec_fmsub(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_FMA, FREG(i->rs1), FREG(i->rs2), FREG(i->rs3) ^ SIGN_BIT);
}
static void exec_fnmsub(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_FMA, FREG(i->rs1) ^ SIGN_BIT, FREG(i->rs2), FREG(i->rs3));
}
static void exec_fnmadd(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    arith(c, i, FOP_FMA, FREG(i->rs1) ^ SIGN_BIT, FREG(i->rs2), FREG(i->rs3) ^ SIGN_BIT);
}

/* ---- min / max ---- */

/* A NaN operand is ignored if the other is a number (canonical NaN only
 * when both are NaN), -0 counts as less than +0, and a signalling NaN
 * raises NV. Never rounds, so the result is one of the operands. */
static void min_max(CPUState *c, DecodedInstr *i, int want_max) {
    uint32_t a = FREG(i->rs1), b = FREG(i->rs2);
    uint32_t result;

    if (is_snan_bits(a) || is_snan_bits(b)) cpu_raise_fflags(c, FFLAG_NV);

    if (is_nan_bits(a) && is_nan_bits(b)) {
        result = CANONICAL_NAN;
    } else if (is_nan_bits(a)) {
        result = b;
    } else if (is_nan_bits(b)) {
        result = a;
    } else if (f_of(a) == f_of(b)) {
        /* Equal, but +0 and -0 are still different results: min prefers
         * the negative one, max the positive one. */
        int a_negative = (a & SIGN_BIT) != 0;
        result = (a_negative != want_max) ? a : b;
    } else {
        result = ((f_of(a) < f_of(b)) != want_max) ? a : b;
    }
    cpu_write_freg(c, i->rd, result);
}

static void exec_fmin(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    min_max(c, i, 0);
}
static void exec_fmax(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    min_max(c, i, 1);
}

/* ---- sign injection (pure bit operations, no flags, no NaN rules) ---- */

static void exec_fsgnj(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    cpu_write_freg(c, i->rd, (FREG(i->rs1) & ~SIGN_BIT) | (FREG(i->rs2) & SIGN_BIT));
}
static void exec_fsgnjn(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    cpu_write_freg(c, i->rd, (FREG(i->rs1) & ~SIGN_BIT) | (~FREG(i->rs2) & SIGN_BIT));
}
static void exec_fsgnjx(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    cpu_write_freg(c, i->rd, FREG(i->rs1) ^ (FREG(i->rs2) & SIGN_BIT));
}

/* ---- comparisons (result in an x register) ---- */

/* A comparison with a NaN is false. feq is quiet: only a signalling NaN
 * raises NV. flt and fle signal: any NaN raises NV. */
static void exec_feq(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    uint32_t a = FREG(i->rs1), b = FREG(i->rs2);
    int unordered = is_nan_bits(a) || is_nan_bits(b);
    if (is_snan_bits(a) || is_snan_bits(b)) cpu_raise_fflags(c, FFLAG_NV);
    cpu_write_reg(c, i->rd, (!unordered && f_of(a) == f_of(b)) ? 1 : 0);
}
static void exec_flt(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    uint32_t a = FREG(i->rs1), b = FREG(i->rs2);
    int unordered = is_nan_bits(a) || is_nan_bits(b);
    if (unordered) cpu_raise_fflags(c, FFLAG_NV);
    cpu_write_reg(c, i->rd, (!unordered && f_of(a) < f_of(b)) ? 1 : 0);
}
static void exec_fle(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    uint32_t a = FREG(i->rs1), b = FREG(i->rs2);
    int unordered = is_nan_bits(a) || is_nan_bits(b);
    if (unordered) cpu_raise_fflags(c, FFLAG_NV);
    cpu_write_reg(c, i->rd, (!unordered && f_of(a) <= f_of(b)) ? 1 : 0);
}

/* ---- conversions ---- */

static void to_int(CPUState *c, DecodedInstr *i, int to_unsigned) {
    uint32_t rm, flags = 0;
    if (!rounding_mode(c, i, &rm)) return;
    uint32_t result = fp_to_int(FREG(i->rs1), to_unsigned, rm, &flags);
    cpu_raise_fflags(c, flags);
    cpu_write_reg(c, i->rd, result);
}

static void from_int(CPUState *c, DecodedInstr *i, int from_unsigned) {
    uint32_t rm, flags = 0;
    if (!rounding_mode(c, i, &rm)) return;
    uint32_t result = int_to_fp(cpu_read_reg(c, i->rs1), from_unsigned, rm, &flags);
    cpu_raise_fflags(c, flags);
    cpu_write_freg(c, i->rd, result);
}

static void exec_fcvt_w_s(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    to_int(c, i, 0);
}
static void exec_fcvt_wu_s(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    to_int(c, i, 1);
}

static void exec_fcvt_s_w(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    from_int(c, i, 0);
}
static void exec_fcvt_s_wu(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    from_int(c, i, 1);
}

/* ---- moves between register files (bits unchanged) ---- */

static void exec_fmv_x_w(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    cpu_write_reg(c, i->rd, FREG(i->rs1));
}
static void exec_fmv_w_x(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    cpu_write_freg(c, i->rd, cpu_read_reg(c, i->rs1));
}

/* ---- classify: exactly one bit set ---- */

/*   0 -inf   1 -normal   2 -subnormal   3 -0
 *   4 +0     5 +subnormal   6 +normal   7 +inf
 *   8 signalling NaN        9 quiet NaN */
static void exec_fclass(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    uint32_t bits = FREG(i->rs1);
    int negative = (bits & SIGN_BIT) != 0;
    uint32_t exponent = (bits >> 23) & 0xFF;
    uint32_t fraction = bits & 0x007fffffu;
    int bit;

    if (exponent == 0xFF) {
        if (fraction == 0) bit = negative ? 0 : 7;
        else               bit = is_snan_bits(bits) ? 8 : 9;
    } else if (exponent == 0) {
        if (fraction == 0) bit = negative ? 3 : 4;
        else               bit = negative ? 2 : 5;
    } else {
        bit = negative ? 1 : 6;
    }
    cpu_write_reg(c, i->rd, 1u << bit);
}

/* ------------------------------------------------------------------ */
/* Registration                                                       */
/* ------------------------------------------------------------------ */

#define FFF (IF_RD_FP | IF_RS1_FP | IF_RS2_FP)   /* fd, fs1, fs2 */

static void reg(const char *mn, uint32_t opcode, int32_t f3, int32_t f7, InstrFormat fmt,
                ExecuteFn fn, uint32_t flags, uint32_t rs2_sel) {
    register_instruction_ex((InstructionHandler){mn, opcode, f3, f7, fmt, fn}, flags, rs2_sel);
}

void register_rv32f(void) {
    reg("flw",       OP_LOAD_FP,  0x2, -1,   FMT_I_LOAD, exec_flw,  IF_RD_FP,  0);
    reg("fsw",       OP_STORE_FP, 0x2, -1,   FMT_S,      exec_fsw,  IF_RS2_FP, 0);

    reg("fadd.s",    OP_FP, -1, 0x00, FMT_R,  exec_fadd,  FFF | IF_HAS_RM, 0);
    reg("fsub.s",    OP_FP, -1, 0x04, FMT_R,  exec_fsub,  FFF | IF_HAS_RM, 0);
    reg("fmul.s",    OP_FP, -1, 0x08, FMT_R,  exec_fmul,  FFF | IF_HAS_RM, 0);
    reg("fdiv.s",    OP_FP, -1, 0x0C, FMT_R,  exec_fdiv,  FFF | IF_HAS_RM, 0);
    reg("fsqrt.s",   OP_FP, -1, 0x2C, FMT_R2, exec_fsqrt, IF_RD_FP | IF_RS1_FP | IF_HAS_RM | IF_RS2_FIXED, 0);

    reg("fsgnj.s",   OP_FP, 0x0, 0x10, FMT_R, exec_fsgnj,  FFF, 0);
    reg("fsgnjn.s",  OP_FP, 0x1, 0x10, FMT_R, exec_fsgnjn, FFF, 0);
    reg("fsgnjx.s",  OP_FP, 0x2, 0x10, FMT_R, exec_fsgnjx, FFF, 0);
    reg("fmin.s",    OP_FP, 0x0, 0x14, FMT_R, exec_fmin,   FFF, 0);
    reg("fmax.s",    OP_FP, 0x1, 0x14, FMT_R, exec_fmax,   FFF, 0);

    reg("feq.s",     OP_FP, 0x2, 0x50, FMT_R, exec_feq, IF_RS1_FP | IF_RS2_FP, 0);
    reg("flt.s",     OP_FP, 0x1, 0x50, FMT_R, exec_flt, IF_RS1_FP | IF_RS2_FP, 0);
    reg("fle.s",     OP_FP, 0x0, 0x50, FMT_R, exec_fle, IF_RS1_FP | IF_RS2_FP, 0);

    reg("fcvt.w.s",  OP_FP, -1, 0x60, FMT_R2, exec_fcvt_w_s,  IF_RS1_FP | IF_HAS_RM | IF_RS2_FIXED, 0);
    reg("fcvt.wu.s", OP_FP, -1, 0x60, FMT_R2, exec_fcvt_wu_s, IF_RS1_FP | IF_HAS_RM | IF_RS2_FIXED, 1);
    reg("fcvt.s.w",  OP_FP, -1, 0x68, FMT_R2, exec_fcvt_s_w,  IF_RD_FP  | IF_HAS_RM | IF_RS2_FIXED, 0);
    reg("fcvt.s.wu", OP_FP, -1, 0x68, FMT_R2, exec_fcvt_s_wu, IF_RD_FP  | IF_HAS_RM | IF_RS2_FIXED, 1);

    reg("fmv.x.w",   OP_FP, 0x0, 0x70, FMT_R2, exec_fmv_x_w, IF_RS1_FP | IF_RS2_FIXED, 0);
    reg("fclass.s",  OP_FP, 0x1, 0x70, FMT_R2, exec_fclass,  IF_RS1_FP | IF_RS2_FIXED, 0);
    reg("fmv.w.x",   OP_FP, 0x0, 0x78, FMT_R2, exec_fmv_w_x, IF_RD_FP  | IF_RS2_FIXED, 0);
    /* Older spellings of the two moves (accepted by RARS too). Registered
     * after the official names, so decoding finds those first. */
    reg("fmv.x.s",   OP_FP, 0x0, 0x70, FMT_R2, exec_fmv_x_w, IF_RS1_FP | IF_RS2_FIXED, 0);
    reg("fmv.s.x",   OP_FP, 0x0, 0x78, FMT_R2, exec_fmv_w_x, IF_RD_FP  | IF_RS2_FIXED, 0);

    /* R4: funct7 holds rs3 and the 2-bit format field (00 = single), so
     * it is "don't care" for the registry. */
    reg("fmadd.s",   OP_FMADD,  -1, -1, FMT_R4, exec_fmadd,  FFF | IF_RS3_FP | IF_HAS_RM, 0);
    reg("fmsub.s",   OP_FMSUB,  -1, -1, FMT_R4, exec_fmsub,  FFF | IF_RS3_FP | IF_HAS_RM, 0);
    reg("fnmsub.s",  OP_FNMSUB, -1, -1, FMT_R4, exec_fnmsub, FFF | IF_RS3_FP | IF_HAS_RM, 0);
    reg("fnmadd.s",  OP_FNMADD, -1, -1, FMT_R4, exec_fnmadd, FFF | IF_RS3_FP | IF_HAS_RM, 0);
}
