#include "control.h"
#include <stdio.h>
#include <string.h>

/* x0 is hardwired to zero, so reading it never depends on an older
 * instruction and writing it never produces a value anyone can consume.
 * Mapping it to REG_NONE here means hazard logic never has to special-case it. */
static inline int reg_or_none(uint32_t r) {
    return (r == 0) ? REG_NONE : (int)r;
}

/* Operand in the x or f register file depending on the handler's flag. */
static inline int operand(uint32_t r, uint32_t flags, uint32_t fp_flag) {
    if (flags & fp_flag) return REG_FP_BASE + (int)(r & 0x1F);
    return reg_or_none(r);
}

uint32_t unified_read(const CPUState *cpu, int r) {
    return REG_IS_FP(r) ? cpu_read_freg(cpu, REG_INDEX(r)) : cpu_read_reg(cpu, r);
}

void unified_write(CPUState *cpu, int r, uint32_t v) {
    if (REG_IS_FP(r)) cpu_write_freg(cpu, REG_INDEX(r), v);
    else              cpu_write_reg(cpu, r, v);
}

const char *unified_name(int r) {
    static char buf[8];
    snprintf(buf, sizeof(buf), "%c%d", REG_IS_FP(r) ? 'f' : 'x', REG_INDEX(r));
    return buf;
}

/* RISC-V load/store funct3: bits [1:0] = log2(size), bit 2 = unsigned (loads). */
static inline void set_mem_width(Control *c, uint32_t funct3) {
    c->mem_size = 1 << (funct3 & 0x3);
    c->mem_unsigned = (funct3 & 0x4) ? 1 : 0;
}

/* The system call convention (isa/rv32i_base.c): the service number is in
 * a7 and its argument in a0. */
#define REG_A0 10
#define REG_A7 17

void control_from_instr(const InstructionHandler *h, const DecodedInstr *d, Control *out) {
    memset(out, 0, sizeof(*out));
    out->src1 = out->src2 = out->src3 = out->dst = REG_NONE;

    /* Each register field as a unified register number, in the register
     * file its IF_*_FP flag selects. Whether the instruction uses the
     * field at all depends on its format, below. */
    uint32_t flags = isa_flags(h);
    int rd  = operand(d->rd,  flags, IF_RD_FP);
    int rs1 = operand(d->rs1, flags, IF_RS1_FP);
    int rs2 = operand(d->rs2, flags, IF_RS2_FP);
    int rs3 = operand(d->rs3, flags, IF_RS3_FP);

    switch (h->format) {
        case FMT_R:
            out->src1 = rs1;
            out->src2 = rs2;
            out->dst = rd;
            break;

        case FMT_R4:
            out->src1 = rs1;
            out->src2 = rs2;
            out->src3 = rs3;
            out->dst = rd;
            break;

        case FMT_R2:      /* the rs2 field is part of the opcode */
        case FMT_I:
        case FMT_I_SHAMT:
        case FMT_CSR:
            out->src1 = rs1;
            out->dst = rd;
            break;

        case FMT_I_LOAD:
            out->src1 = rs1;
            out->dst = rd;
            out->mem_op = MEMOP_LOAD;
            set_mem_width(out, d->funct3);
            break;

        case FMT_S:
            out->src1 = rs1;
            out->src2 = rs2;
            out->mem_op = MEMOP_STORE;
            set_mem_width(out, d->funct3);
            break;

        case FMT_B:
            out->src1 = rs1;
            out->src2 = rs2;
            out->is_branch = 1;
            break;

        case FMT_I_JALR:
            out->src1 = rs1;
            out->dst = rd;
            out->is_jump = 1;
            break;

        case FMT_J:
            out->dst = rd;
            out->is_jump = 1;
            break;

        case FMT_U:
        case FMT_CSRI:    /* the rs1 field is an immediate */
            out->dst = rd;
            break;

        case FMT_I_SYS:   /* ecall: its operands are fixed registers, not fields */
            out->src1 = REG_A7;
            out->src2 = REG_A0;
            out->is_ecall = 1;
            break;
    }
}
