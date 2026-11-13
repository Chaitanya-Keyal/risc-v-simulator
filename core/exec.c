#include "exec.h"

#include <stdio.h>
#include <string.h>

#include "csr.h"

/* ------------------------------------------------------------------ */
/* Faults                                                             */
/* ------------------------------------------------------------------ */

void fault_fetch(Fault* f, uint32_t pc) {
    f->status = CPU_MEM_FAULT;
    f->addr = pc;
    snprintf(f->msg, sizeof(f->msg),
             "instruction fetch out of bounds at pc=0x%08x", pc);
}

void fault_illegal(Fault* f, uint32_t raw, uint32_t pc) {
    f->status = CPU_ILLEGAL_INSTRUCTION;
    f->addr = pc;
    snprintf(f->msg, sizeof(f->msg),
             "unknown instruction 0x%08x at pc=0x%08x (no handler registered)",
             raw, pc);
}

void fault_rounding_mode(Fault* f, uint32_t raw, uint32_t pc) {
    f->status = CPU_ILLEGAL_INSTRUCTION;
    f->addr = pc;
    snprintf(f->msg, sizeof(f->msg),
             "invalid rounding mode in instruction 0x%08x at pc=0x%08x", raw,
             pc);
}

void fault_memory(Fault* f, const char* mnemonic, uint32_t addr) {
    f->status = CPU_MEM_FAULT;
    f->addr = addr;
    snprintf(f->msg, sizeof(f->msg), "%s out of bounds at address 0x%08x",
             mnemonic, addr);
}

void fault_csr(Fault* f, uint32_t csr, uint32_t raw, uint32_t pc) {
    f->status = CPU_ILLEGAL_INSTRUCTION;
    f->addr = pc;
    snprintf(f->msg, sizeof(f->msg),
             "illegal access to csr 0x%03x in instruction 0x%08x at pc=0x%08x",
             csr, raw, pc);
}

void fault_apply(CPUState* cpu, const Fault* f) {
    cpu->status = f->status;
    cpu->fault_addr = f->addr;
    snprintf(cpu->fault_msg, sizeof(cpu->fault_msg), "%s", f->msg);
}

/* ------------------------------------------------------------------ */
/* Datapath steps                                                     */
/* ------------------------------------------------------------------ */

uint32_t exec_read_register(const CPUState* cpu, RegClass cls, uint32_t idx) {
    switch (cls) {
        case REG_INT:
            return cpu_read_reg(cpu, (int)idx);
        case REG_FP:
            return cpu_read_freg(cpu, (int)idx);
        case REG_NONE:
            break;
    }
    return 0;
}

void exec_read_operands(const CPUState* cpu, const InstructionHandler* h,
                        const DecodedInstr* d, ExecCtx* x) {
    x->src1 = exec_read_register(cpu, h->rs1_class, d->rs1);
    x->src2 = exec_read_register(cpu, h->rs2_class, d->rs2);
    x->src3 = exec_read_register(cpu, h->rs3_class, d->rs3);
}

bool exec_rounding_mode(const CPUState* cpu, const InstructionHandler* h,
                        const DecodedInstr* d, uint32_t* rm) {
    if (!h->has_rm) {
        *rm = RM_RNE;
        return true;
    }
    uint32_t mode = d->funct3;
    if (mode == RM_DYN) mode = (cpu->fcsr >> FRM_SHIFT) & FRM_MASK;
    *rm = mode;
    return mode <= RM_RMM;
}

ExecCtx exec_begin(const DecodedInstr* d, uint32_t pc, uint32_t rm) {
    ExecCtx x;
    memset(&x, 0, sizeof(x));
    x.pc = pc;
    x.imm = d->imm;
    x.rm = rm;
    return x;
}

MemStatus exec_memory_access(Memory* mem, const InstructionHandler* h,
                             ExecCtx* x) {
    if (h->mem == MEM_STORE) {
        switch (h->mem_bytes) {
            case 1:
                return memory_write_byte(mem, x->addr, (uint8_t)x->store_value);
            case 2:
                return memory_write_half(mem, x->addr,
                                         (uint16_t)x->store_value);
            default:
                return memory_write_word(mem, x->addr, x->store_value);
        }
    }
    if (h->mem == MEM_LOAD) {
        MemStatus st;
        if (h->mem_bytes == 1) {
            uint8_t v = 0;
            st = memory_read_byte(mem, x->addr, &v);
            x->result = h->mem_signed ? (uint32_t)(int32_t)(int8_t)v : v;
        } else if (h->mem_bytes == 2) {
            uint16_t v = 0;
            st = memory_read_half(mem, x->addr, &v);
            x->result = h->mem_signed ? (uint32_t)(int32_t)(int16_t)v : v;
        } else {
            st = memory_read_word(mem, x->addr, &x->result);
        }
        return st;
    }
    return MEM_OK;
}

bool exec_execute(CPUState* cpu, const InstructionHandler* h,
                  const DecodedInstr* d, ExecCtx* x, Fault* fault) {
    if (h->csr) {
        if (h->csr(cpu, d, x)) return true;
        fault_csr(fault, (uint32_t)d->imm & 0xFFF, d->raw, x->pc);
        return false;
    }
    h->compute(x);
    cpu->fcsr |= x->fflags & FFLAGS_MASK;
    return true;
}

void exec_commit(CPUState* cpu, const InstructionHandler* h,
                 const DecodedInstr* d, const ExecCtx* x) {
    if (h->rd_class == REG_INT) {
        cpu_write_reg(cpu, (int)d->rd, x->result);
    } else if (h->rd_class == REG_FP) {
        cpu_write_freg(cpu, (int)d->rd, x->result);
    }
    if (isa_uses_fp(h) || (h->csr && csr_is_fp((uint32_t)d->imm & 0xFFF))) {
        cpu->fp_used = true;
    }
    cpu->instret++;
}

void exec_commit_ecall(CPUState* cpu, Memory* mem, const InstructionHandler* h,
                       DecodedInstr* d, uint32_t a7, uint32_t a0) {
    uint32_t file_a7 = cpu->regs[17], file_a0 = cpu->regs[10];
    cpu->regs[17] = a7;
    cpu->regs[10] = a0;
    cpu->written = 0;
    exec_commit_serializing(cpu, mem, h, d);
    if (!(cpu->written & (1u << 17))) cpu->regs[17] = file_a7;
    if (!(cpu->written & (1u << 10))) cpu->regs[10] = file_a0;
}

void exec_commit_serializing(CPUState* cpu, Memory* mem,
                             const InstructionHandler* h, DecodedInstr* d) {
    cpu->next_pc = cpu->pc + 4;
    h->execute(cpu, mem, d);
    if (isa_uses_fp(h)) cpu->fp_used = true;
    /* a handler that faulted did not complete */
    if (cpu->status != CPU_ILLEGAL_INSTRUCTION &&
        cpu->status != CPU_MEM_FAULT) {
        cpu->instret++;
    }
}
