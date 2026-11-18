#ifndef MACHINE_H
#define MACHINE_H

/* The simulated computer as the CLI sees it: CPU state, memory, and which
 * execution model drives them. Both models run the same instructions
 * through the same datapath code (core/exec.c) and end in the same
 * architectural state; they differ only in timing. */

#include "cpu_state.h"
#include "memory.h"
#include "pipeline_state.h"
#include "sim_engine.h"

typedef enum { MODEL_SINGLE_CYCLE, MODEL_PIPELINE } SimModel;

typedef struct {
    SimModel model;
    CPUState* cpu;
    Memory* mem;
    Pipeline* pipeline; /* MODEL_PIPELINE only */
    char name[96];      /* the engine's name (machine_engine) */
} Machine;

/* Simulates one clock cycle (one whole instruction for the single-cycle
 * model). Returns the CPU status afterwards. */
CPUStatus machine_step(Machine* m);

/* The SimEngine (core/sim_engine.h) through which the reference ui/ runs
 * this machine. `m` must outlive `e`. */
void machine_engine(Machine* m, SimEngine* e);

#endif /* MACHINE_H */
