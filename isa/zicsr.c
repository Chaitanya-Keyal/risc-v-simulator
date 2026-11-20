#include "zicsr.h"
#include "isa_registry.h"
#include <stdio.h>

#define OP_SYSTEM 0x73

/*
 * The Zicsr instructions, for the three FP CSRs only. All three are views
 * of the one fcsr register:
 *   fflags (CSR_FFLAGS, 0x001)  = fcsr bits 4..0   (NV DZ OF UF NX)
 *   frm    (CSR_FRM,    0x002)  = fcsr bits 7..5   (rounding mode)
 *   fcsr   (CSR_FCSR,   0x003)  = frm << 5 | fflags
 * The CSR number is in i->imm. Every instruction writes the OLD CSR value
 * to rd. csrrw/csrrwi then write the source; csrrs/csrrc (and the i forms)
 * set / clear the source's bits, but do not write at all when the source
 * is x0 (or uimm 0). In the immediate forms the rs1 field IS the 5-bit
 * immediate. Any other CSR number makes the instruction illegal.
 */

typedef enum { CSR_OP_WRITE, CSR_OP_SET, CSR_OP_CLEAR } CsrOp;

/* Where a CSR lives inside fcsr. Returns 0 if there is no such CSR. */
static int csr_field(int32_t csr, uint32_t *shift, uint32_t *mask) {
    switch (csr) {
        case CSR_FFLAGS: *shift = 0;              *mask = FCSR_FFLAGS_MASK; return 1;
        case CSR_FRM:    *shift = FCSR_FRM_SHIFT; *mask = FCSR_FRM_MASK;    return 1;
        case CSR_FCSR:   *shift = 0;              *mask = FCSR_MASK;        return 1;
        default:         return 0;
    }
}

/* The whole instruction: rd = CSR, then (if `write`) CSR = op(CSR, src).
 * Bits of src that the CSR does not have are dropped. */
static void csr_access(CPUState *c, const DecodedInstr *i, CsrOp op, uint32_t src, int write) {
    uint32_t shift, mask;
    if (!csr_field(i->imm, &shift, &mask)) {
        c->status = CPU_ILLEGAL_INSTRUCTION;
        c->fault_addr = c->pc;
        snprintf(c->fault_msg, sizeof(c->fault_msg),
                 "unknown CSR 0x%03x at pc=0x%08x (only fflags, frm and fcsr exist)",
                 (unsigned)i->imm, c->pc);
        return;
    }

    uint32_t old = (c->fcsr >> shift) & mask;
    if (write) {
        uint32_t value = old;
        switch (op) {
            case CSR_OP_WRITE: value = src;        break;
            case CSR_OP_SET:   value = old | src;  break;
            case CSR_OP_CLEAR: value = old & ~src; break;
        }
        c->fcsr = (c->fcsr & ~(mask << shift)) | ((value & mask) << shift);
    }
    cpu_write_reg(c, i->rd, old);
}

static void exec_csrrw(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    csr_access(c, i, CSR_OP_WRITE, cpu_read_reg(c, i->rs1), 1);
}
static void exec_csrrs(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    csr_access(c, i, CSR_OP_SET, cpu_read_reg(c, i->rs1), i->rs1 != 0);
}
static void exec_csrrc(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    csr_access(c, i, CSR_OP_CLEAR, cpu_read_reg(c, i->rs1), i->rs1 != 0);
}
/* Immediate forms: the rs1 field holds a 5-bit unsigned immediate. */
static void exec_csrrwi(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    csr_access(c, i, CSR_OP_WRITE, i->rs1, 1);
}
static void exec_csrrsi(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    csr_access(c, i, CSR_OP_SET, i->rs1, i->rs1 != 0);
}
static void exec_csrrci(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    csr_access(c, i, CSR_OP_CLEAR, i->rs1, i->rs1 != 0);
}

void register_zicsr(void) {
    register_instruction((InstructionHandler){"csrrw",  OP_SYSTEM, 0x1, -1, FMT_CSR,  exec_csrrw});
    register_instruction((InstructionHandler){"csrrs",  OP_SYSTEM, 0x2, -1, FMT_CSR,  exec_csrrs});
    register_instruction((InstructionHandler){"csrrc",  OP_SYSTEM, 0x3, -1, FMT_CSR,  exec_csrrc});
    register_instruction((InstructionHandler){"csrrwi", OP_SYSTEM, 0x5, -1, FMT_CSRI, exec_csrrwi});
    register_instruction((InstructionHandler){"csrrsi", OP_SYSTEM, 0x6, -1, FMT_CSRI, exec_csrrsi});
    register_instruction((InstructionHandler){"csrrci", OP_SYSTEM, 0x7, -1, FMT_CSRI, exec_csrrci});
}
