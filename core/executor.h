#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "cpu_state.h"
#include "memory.h"

/* The single-cycle model: runs exactly one complete fetch-decode-execute-
 * writeback per call, so cycles == instructions. It is the reference the
 * pipeline (pipeline/) is checked against: both use the same datapath steps
 * from exec.h, so they must end in the same state. Returns the resulting
 * CPUStatus; callers stop once it is not CPU_RUNNING. */
CPUStatus execute_cycle(CPUState* cpu, Memory* mem);

#endif /* EXECUTOR_H */
