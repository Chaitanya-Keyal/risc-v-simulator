#ifndef MACHINE_H
#define MACHINE_H

/* The simulated computer as the CLI sees it: CPU state, memory, and which
 * execution model drives them. Both models run the same instructions
 * through the same datapath code (core/exec.c) and end in the same
 * architectural state; they differ only in timing. */

#include "cpu_state.h"
#include "memory.h"
#include "pipeline_state.h"

typedef enum { MODEL_SINGLE_CYCLE, MODEL_PIPELINE } SimModel;

typedef struct {
    SimModel model;
    CPUState* cpu;
    Memory* mem;
    Pipeline* pipeline; /* MODEL_PIPELINE only */
} Machine;

/* Simulates one clock cycle (one whole instruction for the single-cycle
 * model). Returns the CPU status afterwards. */
CPUStatus machine_step(Machine* m);

#endif /* MACHINE_H */
