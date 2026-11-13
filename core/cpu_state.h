#ifndef CPU_STATE_H
#define CPU_STATE_H

#include <stdbool.h>
#include <stdint.h>

#define NUM_REGS 32

/* Overall machine status. This is the C substitute for exceptions:
 * every layer of the simulator checks/sets this instead of throwing. */
typedef enum {
    CPU_RUNNING = 0,
    CPU_HALTED,              /* program stopped itself with ebreak */
    CPU_ILLEGAL_INSTRUCTION, /* decoder found no matching handler */
    CPU_MEM_FAULT,           /* out-of-bounds memory access */
    CPU_ECALL_EXIT           /* program executed an "exit" syscall */
} CPUStatus;

/* fcsr = frm (bits 7:5, dynamic rounding mode) | fflags (bits 4:0, sticky
 * IEEE-754 exception flags). Bit positions are fixed by the F extension. */
#define FFLAGS_NX 0x01u /* inexact */
#define FFLAGS_UF 0x02u /* underflow */
#define FFLAGS_OF 0x04u /* overflow */
#define FFLAGS_DZ 0x08u /* divide by zero */
#define FFLAGS_NV 0x10u /* invalid operation */
#define FFLAGS_MASK 0x1Fu
#define FRM_SHIFT 5
#define FRM_MASK 0x7u

/* Rounding modes, as encoded in an instruction's rm field and in fcsr.frm */
enum {
    RM_RNE = 0, /* round to nearest, ties to even */
    RM_RTZ = 1, /* round towards zero */
    RM_RDN = 2, /* round down (towards -infinity) */
    RM_RUP = 3, /* round up (towards +infinity) */
    RM_RMM = 4, /* round to nearest, ties to max magnitude */
    RM_DYN = 7  /* instruction field only: use fcsr.frm */
};

typedef struct {
    uint32_t regs[NUM_REGS];  /* x0..x31. x0 always reads as 0 (accessors) */
    uint32_t fregs[NUM_REGS]; /* f0..f31 as raw IEEE-754 single bit patterns */
    uint32_t fcsr;            /* frm | fflags, see above */
    uint32_t pc;
    uint32_t next_pc; /* handlers write here; the engine commits it to pc */
    CPUStatus status;
    uint64_t cycle_count; /* clock cycles simulated */
    uint64_t instret;     /* instructions completed (retired) */
    bool fp_used;         /* an F-extension instruction has completed */
    uint32_t written;     /* x registers written, one bit each (see
                             exec_commit_ecall) */
    int32_t exit_code;    /* argument of the exit syscall (0 for a7 = 10) */

    /* Diagnostics for the CLI when something goes wrong */
    uint32_t fault_addr;
    char fault_msg[128];
} CPUState;

void cpu_reset(CPUState* cpu, uint32_t start_pc);

/* Always go through these functions to touch registers -- this is the
 * single place that enforces x0 == 0, and keeps that rule from being
 * reimplemented (and potentially forgotten) in every instruction handler.
 * The FP register file has no hardwired register (f0 is an ordinary one). */
uint32_t cpu_read_reg(const CPUState* cpu, int idx);
void cpu_write_reg(CPUState* cpu, int idx, uint32_t value);
uint32_t cpu_read_freg(const CPUState* cpu, int idx);
void cpu_write_freg(CPUState* cpu, int idx, uint32_t value);

/* ABI register names (zero, ra, sp, ... / ft0, fs0, fa0, ...) used by the
 * assembler, the disassembler and the CLI */
const char* cpu_reg_abi_name(int idx);
const char* cpu_freg_abi_name(int idx);

/* Return -1 if the name is not a register of that file. Integer registers
 * accept "xN", ABI names and "fp"; FP registers accept "fN" and ABI names.
 * Matching is case-insensitive. */
int cpu_reg_index_from_name(const char* name);
int cpu_freg_index_from_name(const char* name);

const char* cpu_status_str(CPUStatus status);

#endif /* CPU_STATE_H */
