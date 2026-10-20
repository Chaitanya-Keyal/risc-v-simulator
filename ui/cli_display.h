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

#define MAX_MEMORY_DUMPS 8

typedef struct {
    uint64_t max_cycles; /* --max-cycles: instructions, see run_batch() */
    bool trace;          /* print every cycle */
    bool stats;          /* print statistics (always on for the pipeline) */
    bool diagram;        /* the instruction x cycle chart (pipeline only) */
    int n_dumps;
    uint32_t dump_addr[MAX_MEMORY_DUMPS], dump_len[MAX_MEMORY_DUMPS];
} BatchOptions;

/* Interactive step-debugger */
void run_repl(Machine* m);

/* Non-interactive: run to completion (or max_cycles instructions), then
 * dump the final state. Used by the test scripts and for grading. */
void run_batch(Machine* m, const BatchOptions* opts);

#endif /* CLI_DISPLAY_H */
