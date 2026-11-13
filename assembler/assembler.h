#ifndef ASSEMBLER_H
#define ASSEMBLER_H

#include <stdbool.h>
#include <stdint.h>

#include "memory.h"

typedef enum {
    ASM_OK = 0,
    ASM_ERR_IO,
    ASM_ERR_SYNTAX,
    ASM_ERR_UNKNOWN_MNEMONIC,
    ASM_ERR_BAD_OPERAND,
    ASM_ERR_UNDEFINED_SYMBOL,
    ASM_ERR_DUPLICATE_SYMBOL,
    ASM_ERR_MEMORY,
    ASM_ERR_TOO_MANY_LINES
} AsmStatus;

typedef struct {
    char message[256];
    int line_number; /* 1-based; 0 if not applicable */
} AsmError;

typedef struct {
    uint32_t entry_point; /* main, else _start, else first .text insn, else 0 */
    uint32_t end;         /* one past the last byte the program occupies */
    bool uses_fp;         /* it contains floating-point instructions */
} AsmResult;

/* Two-pass assembler. Reads RISC-V assembly from `filename` and writes the
 * encoded program (instructions and data, in source order) into `mem`
 * starting at address 0. Pass 1 lays the program out and records every
 * label's address (it is repeated until constants used before their
 * definition have settled); pass 2 encodes, now that forward references
 * resolve.
 *
 * It uses the SAME instruction registry (core/isa_registry.h) as the
 * simulator's decoder, so any registered instruction -- base or extension
 * -- is assemblable without touching this code. On top of the registered
 * instructions it understands the usual pseudo-instructions and directives
 * (see asm_instr.c and assembler.c). */
AsmStatus assemble_file(const char* filename, Memory* mem, AsmResult* result,
                        AsmError* err);

#endif /* ASSEMBLER_H */
