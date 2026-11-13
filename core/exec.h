#ifndef EXEC_H
#define EXEC_H

/*
 * The datapath steps every execution model performs on an instruction,
 * factored out so the single-cycle model and the pipeline share them:
 *
 *   read operands -> compute() -> memory access -> commit (writeback)
 *
 * The single-cycle model calls them back to back; the pipeline calls them
 * from its ID, EX, MEM and WB stages. Because both use exactly this code,
 * both must end in the same architectural state for any program -- the
 * test suite checks that they do.
 */

#include "cpu_state.h"
#include "isa_registry.h"
#include "memory.h"

/* A fault an instruction raised. The pipeline carries one down to WB and
 * only applies it there, so faults on squashed (wrong-path) instructions
 * never become visible. Both models build them with the same functions,
 * which keeps their messages identical. */
typedef struct {
    CPUStatus status; /* CPU_RUNNING means "no fault" */
    uint32_t addr;    /* becomes cpu->fault_addr */
    char msg[128];
} Fault;

void fault_fetch(Fault* f, uint32_t pc);
void fault_illegal(Fault* f, uint32_t raw, uint32_t pc);
void fault_rounding_mode(Fault* f, uint32_t raw, uint32_t pc);
void fault_memory(Fault* f, const char* mnemonic, uint32_t addr);
void fault_csr(Fault* f, uint32_t csr, uint32_t raw, uint32_t pc);
void fault_apply(CPUState* cpu, const Fault* f);

/* Value of operand register `idx` in register file `cls`. */
uint32_t exec_read_register(const CPUState* cpu, RegClass cls, uint32_t idx);

/* Fills x->src1..src3 from the register file. */
void exec_read_operands(const CPUState* cpu, const InstructionHandler* h,
                        const DecodedInstr* d, ExecCtx* x);

/* Resolves the rounding mode of an FP instruction: the static rm field, or
 * fcsr.frm when the field says DYN. Returns false if the result is not a
 * valid mode (5 or 6), which makes the instruction illegal. */
bool exec_rounding_mode(const CPUState* cpu, const InstructionHandler* h,
                        const DecodedInstr* d, uint32_t* rm);

/* Starts a datapath run: inputs from the decoded instruction. */
ExecCtx exec_begin(const DecodedInstr* d, uint32_t pc, uint32_t rm);

/* The memory step of a load (fills x->result) or store. */
MemStatus exec_memory_access(Memory* mem, const InstructionHandler* h,
                             ExecCtx* x);

/* Runs a compute- or csr-style instruction's EX work on operands already
 * in x: compute() and its FP flags (sticky, ORed into fcsr now, as lab
 * sheet 5's EX stage does), or the CSR access. Returns false if a CSR
 * access was illegal (fault filled in). */
bool exec_execute(CPUState* cpu, const InstructionHandler* h,
                  const DecodedInstr* d, ExecCtx* x, Fault* fault);

/* Retires a compute- or csr-style instruction: writes rd and counts it. */
void exec_commit(CPUState* cpu, const InstructionHandler* h,
                 const DecodedInstr* d, const ExecCtx* x);

/* Retires a serializing instruction by running its execute function.
 * cpu->pc must be the instruction's address; cpu->next_pc is set to pc + 4
 * first and may be changed by the handler. */
void exec_commit_serializing(CPUState* cpu, Memory* mem,
                             const InstructionHandler* h, DecodedInstr* d);

/* exec_commit_serializing() for an ecall whose a7 and a0 were read by the
 * pipeline (ID, then forwarding): the handler sees those values, which
 * differ from the register file only when no hazard unit kept them fresh.
 * Afterwards a7 and a0 keep their register-file values unless the handler
 * wrote them (a result in a0). */
void exec_commit_ecall(CPUState* cpu, Memory* mem, const InstructionHandler* h,
                       DecodedInstr* d, uint32_t a7, uint32_t a0);

#endif /* EXEC_H */
