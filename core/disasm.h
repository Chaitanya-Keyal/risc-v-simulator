#ifndef DISASM_H
#define DISASM_H

#include <stddef.h>
#include <stdint.h>

#include "isa_registry.h"

/* Renders the instruction at `pc` as assembly text using ABI register
 * names, e.g. "lw a0, 8(sp)" or "fadd.s fa0, fa1, fa2, rtz". Branch and
 * jump targets are shown as absolute addresses. Driven entirely by the
 * registry entry, so extension instructions disassemble for free. */
void disasm(const InstructionHandler* h, const DecodedInstr* d, uint32_t pc,
            char* buf, size_t size);

/* Decodes the instruction word `raw` and disassembles it, or writes
 * ".word 0x...." if no handler matches. */
void disasm_word(uint32_t raw, uint32_t pc, char* buf, size_t size);

#endif /* DISASM_H */
