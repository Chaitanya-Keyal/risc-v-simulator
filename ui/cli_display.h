#ifndef CLI_DISPLAY_H
#define CLI_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

#include "cpu_state.h"
#include "machine.h"
#include "memory.h"

void print_registers(const CPUState* cpu);
void print_fp_registers(const CPUState* cpu);
void print_status(const CPUState* cpu);
void print_memory_range(const Memory* mem, uint32_t base_addr, uint32_t length);

typedef struct {
    uint32_t addr, len;
} MemoryRange;

typedef struct {
    uint64_t max_cycles; /* --max-cycles: instructions, see run_batch() */
    bool trace;          /* print every cycle */
    bool stats;          /* print statistics (always on for the pipeline) */
    bool diagram;        /* the instruction x cycle chart (pipeline only) */
    MemoryRange* dumps;  /* every --dump-mem range, in order (malloc'd) */
    int n_dumps;
} BatchOptions;

/* Interactive step-debugger */
void run_repl(Machine* m);

/* Non-interactive: run to completion (or max_cycles instructions), then
 * dump the final state. Used by the test scripts and for grading. */
void run_batch(Machine* m, const BatchOptions* opts);

/* run_batch() in two steps: run the program (with --trace, tracing it),
 * then print the final state and statistics. */
void batch_run(Machine* m, const BatchOptions* opts);
void batch_report(Machine* m, const BatchOptions* opts);

#endif /* CLI_DISPLAY_H */
