#include "zicsr.h"

#include "csr.h"
#include "isa_registry.h"

#define OP_SYSTEM 0x73

typedef enum { CSR_RW, CSR_RS, CSR_RC } CsrOp;

/* t = csr; csr = new value; rd = t. A write is attempted for every csrrw,
 * but for csrrs/csrrc only when the operand register/immediate is non-zero
 * (so "csrr rd, cycle" can read a read-only counter). Touching a CSR that
 * does not exist, or writing a read-only one, is an illegal instruction,
 * and then nothing changes. This runs in EX in the pipeline (lab sheet 5:
 * fcsr is read and written in EX, in program order), with `operand` the
 * forwarded rs1 value or the 5-bit immediate. */
static bool csr_access(CPUState* c, const DecodedInstr* i, ExecCtx* x,
                       uint32_t operand, CsrOp op) {
    uint32_t csr = (uint32_t)i->imm & 0xFFF, old;
    bool write = op == CSR_RW || i->rs1 != 0;
    if (!csr_read(c, csr, &old)) return false;
    if (write) {
        uint32_t value = op == CSR_RW   ? operand
                         : op == CSR_RS ? (old | operand)
                                        : (old & ~operand);
        if (!csr_write(c, csr, value)) return false;
    }
    x->result = old;
    return true;
}

static bool csrrw(CPUState* c, const DecodedInstr* i, ExecCtx* x) {
    return csr_access(c, i, x, x->src1, CSR_RW);
}
static bool csrrs(CPUState* c, const DecodedInstr* i, ExecCtx* x) {
    return csr_access(c, i, x, x->src1, CSR_RS);
}
static bool csrrc(CPUState* c, const DecodedInstr* i, ExecCtx* x) {
    return csr_access(c, i, x, x->src1, CSR_RC);
}
/* immediate forms: the rs1 field holds a 5-bit unsigned constant */
static bool csrrwi(CPUState* c, const DecodedInstr* i, ExecCtx* x) {
    return csr_access(c, i, x, i->rs1, CSR_RW);
}
static bool csrrsi(CPUState* c, const DecodedInstr* i, ExecCtx* x) {
    return csr_access(c, i, x, i->rs1, CSR_RS);
}
static bool csrrci(CPUState* c, const DecodedInstr* i, ExecCtx* x) {
    return csr_access(c, i, x, i->rs1, CSR_RC);
}

// clang-format off
static const InstructionHandler zicsr[] = {
    {"csrrw",  OP_SYSTEM, 0x1, ANY, FMT_CSR,   .csr = csrrw},
    {"csrrs",  OP_SYSTEM, 0x2, ANY, FMT_CSR,   .csr = csrrs},
    {"csrrc",  OP_SYSTEM, 0x3, ANY, FMT_CSR,   .csr = csrrc},
    {"csrrwi", OP_SYSTEM, 0x5, ANY, FMT_CSR_I, .csr = csrrwi},
    {"csrrsi", OP_SYSTEM, 0x6, ANY, FMT_CSR_I, .csr = csrrsi},
    {"csrrci", OP_SYSTEM, 0x7, ANY, FMT_CSR_I, .csr = csrrci},
};
// clang-format on

void register_zicsr(void) {
    for (unsigned i = 0; i < sizeof(zicsr) / sizeof(zicsr[0]); i++) {
        register_instruction(zicsr[i]);
    }
}
