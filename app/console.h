#ifndef CONSOLE_H
#define CONSOLE_H

/*
 * Everything this simulator prints beyond the course's reference ui/
 * (ui/cli_display.c, which the evaluator swaps in and which prints the
 * batch dump itself): the interactive debugger, and what a batch run adds
 * after the dump when asked to.
 */

#include <stdbool.h>
#include <stdint.h>

#include "machine.h"

typedef struct {
    uint32_t addr, len;
} MemoryRange;

typedef struct {
    bool details;       /* --stats: where the cycles went */
    bool fregs;         /* --fregs: the f registers and fcsr */
    bool diagram;       /* --diagram: the instruction x cycle chart */
    MemoryRange* dumps; /* every --dump-mem range, in order (malloc'd) */
    int n_dumps;
} BatchOptions;

/* The interactive step-debugger (a richer one than the reference ui/'s:
 * fregs, precise breakpoints in the pipeline, the pipeline's stage view) */
void console_repl(Machine* m);

/* What a batch run prints after the reference ui/'s dump: --stats details,
 * --fregs, --diagram, --dump-mem. */
void console_batch_extras(const Machine* m, const BatchOptions* opts);

#endif /* CONSOLE_H */
