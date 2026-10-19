#include "rv32m.h"

#include <stdint.h>

#include "isa_registry.h"

#define OP_R 0x33
#define FUNCT7_MULDIV 0x01

/* =======================  Multiply  ======================= */
/* mul keeps the low 32 bits of the product; the mulh variants keep the high
 * 32 bits of the full 64-bit product, treating each operand as signed (s)
 * or unsigned (u). Casting the 64-bit product to uint64_t before shifting
 * gives its two's-complement high half without relying on how the compiler
 * shifts negative numbers. */

static void exec_mul(ExecCtx* x) { x->result = x->src1 * x->src2; }

static void exec_mulh(ExecCtx* x) {
    int64_t p = (int64_t)(int32_t)x->src1 * (int64_t)(int32_t)x->src2;
    x->result = (uint32_t)((uint64_t)p >> 32);
}

static void exec_mulhsu(ExecCtx* x) {
    /* |signed * unsigned| < 2^63, so the product fits in an int64_t */
    int64_t p = (int64_t)(int32_t)x->src1 * (int64_t)x->src2;
    x->result = (uint32_t)((uint64_t)p >> 32);
}

static void exec_mulhu(ExecCtx* x) {
    uint64_t p = (uint64_t)x->src1 * (uint64_t)x->src2;
    x->result = (uint32_t)(p >> 32);
}

/* =======================  Divide  ======================= */
/* C and RISC-V both round the quotient towards zero and give the remainder
 * the sign of the dividend. The two special cases C leaves undefined:
 *   x / 0          -> quotient all ones (-1),  remainder x
 *   INT32_MIN / -1 -> quotient INT32_MIN,      remainder 0   (overflow) */

static void exec_div(ExecCtx* x) {
    int32_t a = (int32_t)x->src1, b = (int32_t)x->src2;
    if (b == 0) {
        x->result = UINT32_MAX;
    } else if (a == INT32_MIN && b == -1) {
        x->result = (uint32_t)INT32_MIN;
    } else {
        x->result = (uint32_t)(a / b);
    }
}

static void exec_divu(ExecCtx* x) {
    x->result = x->src2 == 0 ? UINT32_MAX : x->src1 / x->src2;
}

static void exec_rem(ExecCtx* x) {
    int32_t a = (int32_t)x->src1, b = (int32_t)x->src2;
    if (b == 0) {
        x->result = (uint32_t)a;
    } else if (a == INT32_MIN && b == -1) {
        x->result = 0;
    } else {
        x->result = (uint32_t)(a % b);
    }
}

static void exec_remu(ExecCtx* x) {
    x->result = x->src2 == 0 ? x->src1 : x->src1 % x->src2;
}

// clang-format off
static const InstructionHandler rv32m[] = {
    /* mnemonic, opcode, funct3, funct7, format, execute, compute */
    {"mul",    OP_R, 0x0, FUNCT7_MULDIV, FMT_R, NULL, exec_mul,    .unit = UNIT_MUL},
    {"mulh",   OP_R, 0x1, FUNCT7_MULDIV, FMT_R, NULL, exec_mulh,   .unit = UNIT_MUL},
    {"mulhsu", OP_R, 0x2, FUNCT7_MULDIV, FMT_R, NULL, exec_mulhsu, .unit = UNIT_MUL},
    {"mulhu",  OP_R, 0x3, FUNCT7_MULDIV, FMT_R, NULL, exec_mulhu,  .unit = UNIT_MUL},
    {"div",    OP_R, 0x4, FUNCT7_MULDIV, FMT_R, NULL, exec_div,    .unit = UNIT_DIV},
    {"divu",   OP_R, 0x5, FUNCT7_MULDIV, FMT_R, NULL, exec_divu,   .unit = UNIT_DIV},
    {"rem",    OP_R, 0x6, FUNCT7_MULDIV, FMT_R, NULL, exec_rem,    .unit = UNIT_DIV},
    {"remu",   OP_R, 0x7, FUNCT7_MULDIV, FMT_R, NULL, exec_remu,   .unit = UNIT_DIV},
};
// clang-format on

void register_rv32m(void) {
    for (unsigned i = 0; i < sizeof(rv32m) / sizeof(rv32m[0]); i++) {
        register_instruction(rv32m[i]);
    }
}
