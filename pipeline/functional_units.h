#ifndef FUNCTIONAL_UNITS_H
#define FUNCTIONAL_UNITS_H

/*
 * The EX stage's functional units, after Hennessy & Patterson's pipeline
 * with multicycle FP operations (Appendix C):
 *
 *   unit    instructions                                  latency  pipelined
 *   int     ALU ops, address generation, branches,           1       yes
 *           FP moves / sign injection / classify
 *   fpadd   fadd/fsub, compares, min/max, conversions        4       yes
 *   mul     mul*, fmul, fused multiply-add                   7       yes
 *   div     div/rem, fdiv, fsqrt                            25       no
 *
 * "Latency" is the number of cycles an instruction spends in EX. A pipelined
 * unit accepts a new instruction every cycle; an unpipelined one is busy
 * until its current instruction finishes. Latencies can be changed with
 * --latency (e.g. --latency div=10,mul=3).
 */

#include <stdbool.h>

#include "isa_registry.h"

/* Upper bound for --latency: keeps the in-flight list (Pipeline.fu) small */
#define MAX_LATENCY 32

typedef struct {
    const char* name;
    unsigned latency;
    bool pipelined;
} FuncUnitConfig;

void functional_units_default(FuncUnitConfig units[NUM_UNITS]);

/* Parses "name=n[,name=n...]" into units. Returns false on a bad spec. */
bool functional_units_parse(FuncUnitConfig units[NUM_UNITS], const char* spec);

#endif /* FUNCTIONAL_UNITS_H */
