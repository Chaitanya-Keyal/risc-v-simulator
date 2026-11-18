#ifndef SIM_ENGINE_H
#define SIM_ENGINE_H

/*
 * The interface through which the course's reference ui/ (cli_display.c)
 * drives an execution engine: run_batch() and run_repl() step it one clock
 * cycle at a time, print what each pipeline stage holds, and print the
 * engine's statistics. Both execution models provide one (machine.c), so
 * the reference ui/ runs either of them without knowing which it is.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cpu_state.h"
#include "memory.h"

/* At most this many stages are shown on a trace line */
#define SIM_MAX_STAGES 8

/* What one stage holds in the coming cycle */
typedef struct {
    const char* label; /* "IF", "ID", "EX", "MEM", "WB" */
    uint32_t pc;       /* the instruction's address, unless a bubble */
    bool is_bubble;
} PipelineStageView;

typedef struct SimEngine SimEngine;

struct SimEngine {
    const char* name; /* shown by the debugger */
    CPUState* cpu;
    Memory* mem;

    /* Simulates one clock cycle. */
    void (*step)(SimEngine* e);

    /* Fills views[0..n) with what each stage holds in the coming cycle and
     * returns n (at most max). */
    int (*stage_views)(const SimEngine* e, PipelineStageView* views, int max);

    /* Writes the statistics, one "name = value" line each, into buf (NUL
     * terminated, at most size bytes). NULL if the engine has none. */
    void (*format_stats)(const SimEngine* e, char* buf, size_t size);

    void* impl; /* the engine's own state (a Machine) */
};

#endif /* SIM_ENGINE_H */
