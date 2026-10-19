#include "zicsr.h"

#include <stdio.h>

#include "csr.h"
#include "isa_registry.h"

#define OP_SYSTEM 0x73

typedef enum { CSR_RW, CSR_RS, CSR_RC } CsrOp;

/* t = csr; csr = new value; rd = t. A write is attempted for every csrrw,
 * but for csrrs/csrrc only when the operand register/immediate is non-zero
 * (so "csrr rd, cycle" can read a read-only counter). Touching a CSR that
 * does not exist, or writing a read-only one, is an illegal instruction. */
static void csr_access(CPUState* c, DecodedInstr* i, uint32_t operand,
                       bool operand_nonzero, CsrOp op) {
    uint32_t csr = (uint32_t)i->imm, old;
    bool write = op == CSR_RW || operand_nonzero;
    if (!csr_read(c, csr, &old)) goto illegal;
    if (write) {
        uint32_t value = op == CSR_RW   ? operand
                         : op == CSR_RS ? (old | operand)
                                        : (old & ~operand);
        if (!csr_write(c, csr, value)) goto illegal;
    }
    cpu_write_reg(c, (int)i->rd, old);
    if (csr_is_fp(csr)) c->fp_used = true;
    return;

illegal:
    c->status = CPU_ILLEGAL_INSTRUCTION;
    c->fault_addr = c->pc;
    snprintf(c->fault_msg, sizeof(c->fault_msg),
             "illegal access to csr 0x%03x in instruction 0x%08x at pc=0x%08x",
             csr, i->raw, c->pc);
}

static void exec_csrrw(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    csr_access(c, i, cpu_read_reg(c, (int)i->rs1), i->rs1 != 0, CSR_RW);
}
static void exec_csrrs(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    csr_access(c, i, cpu_read_reg(c, (int)i->rs1), i->rs1 != 0, CSR_RS);
}
static void exec_csrrc(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    csr_access(c, i, cpu_read_reg(c, (int)i->rs1), i->rs1 != 0, CSR_RC);
}
/* immediate forms: the rs1 field holds a 5-bit unsigned constant */
static void exec_csrrwi(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    csr_access(c, i, i->rs1, i->rs1 != 0, CSR_RW);
}
static void exec_csrrsi(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    csr_access(c, i, i->rs1, i->rs1 != 0, CSR_RS);
}
static void exec_csrrci(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    csr_access(c, i, i->rs1, i->rs1 != 0, CSR_RC);
}

// clang-format off
static const InstructionHandler zicsr[] = {
    /* mnemonic, opcode, funct3, funct7, format, execute */
    {"csrrw",  OP_SYSTEM, 0x1, ANY, FMT_CSR,   exec_csrrw},
    {"csrrs",  OP_SYSTEM, 0x2, ANY, FMT_CSR,   exec_csrrs},
    {"csrrc",  OP_SYSTEM, 0x3, ANY, FMT_CSR,   exec_csrrc},
    {"csrrwi", OP_SYSTEM, 0x5, ANY, FMT_CSR_I, exec_csrrwi},
    {"csrrsi", OP_SYSTEM, 0x6, ANY, FMT_CSR_I, exec_csrrsi},
    {"csrrci", OP_SYSTEM, 0x7, ANY, FMT_CSR_I, exec_csrrci},
};
// clang-format on

void register_zicsr(void) {
    for (unsigned i = 0; i < sizeof(zicsr) / sizeof(zicsr[0]); i++) {
        register_instruction(zicsr[i]);
    }
}
