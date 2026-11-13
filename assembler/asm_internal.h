#ifndef ASM_INTERNAL_H
#define ASM_INTERNAL_H

/* Definitions shared by the three assembler source files:
 *   assembler.c  -- the two-pass driver, labels and directives
 *   asm_lex.c    -- splitting lines, expressions, registers, strings
 *   asm_instr.c  -- encoding instructions and pseudo-instructions */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "assembler.h"
#include "isa_registry.h"
#include "memory.h"

#define ASM_MAX_OPERANDS 1024 /* per line (data directives can list many) */

typedef struct {
    char name[64];
    int64_t value;    /* address of a label, or the value of a constant */
    bool is_constant; /* defined by .equ/.set instead of name: */
    bool is_address;  /* a label, or a constant computed from one */
    bool unresolved;  /* a constant computed from an undefined symbol */
    bool used_early;  /* pass 2 read it before reaching its definition */
    int defined_in;   /* the walk over the source that last defined it */
} Symbol;

/* A name defined by .eqv and the text that replaces it */
typedef struct {
    char name[64];
    char* text;
} Eqv;

typedef struct {
    int pass; /* 1: lay out and record labels, 2: encode and emit */
    int walk; /* walks over the source so far (pass 1 may take several) */
    Memory* mem;
    AsmError* err;
    int lineno;    /* source line being assembled (1-based) */
    uint32_t addr; /* location counter: where the next byte goes */
    uint32_t end;  /* one past the highest byte emitted so far */
    bool in_text;  /* inside a .text section */
    bool strict;   /* undefined symbols are errors even in pass 1 */
    bool ended;    /* .end seen: the rest of the source is ignored */
    bool have_text_start;
    bool uses_fp; /* an F instruction, or a CSR access to fflags/frm/fcsr */
    uint32_t text_start; /* address of the first instruction in .text */
    Symbol* symbols;
    int nsymbols, symbol_capacity;
    Eqv* eqvs; /* the .eqv names defined so far in this walk */
    int neqvs, eqv_capacity;
    /* Labels seen since the last byte was emitted. They are bound to the
     * address of the next byte, so a label on its own line followed by an
     * instruction gets the instruction's (aligned) address. */
    int pending[64];
    int npending;
} Assembler;

/* Result of evaluating an expression */
typedef struct {
    int64_t value;
    bool uses_label; /* refers to an address (a label, or a constant set
                        from one), not just to numbers */
    bool unresolved; /* depends on a symbol not defined yet (read as 0) */
} ExprValue;

/* Operand fields of one instruction, before encoding */
typedef struct {
    uint32_t rd, rs1, rs2, rs3;
    int32_t imm; /* immediate / offset / CSR number / shamt */
    uint32_t rm; /* rounding-mode field (RM_DYN when not written) */
} Fields;

/* ---- asm_lex.c ---- */
char* asm_trim(char* s);
bool asm_symbol_start(char c); /* may a symbol name start with c? */
bool asm_symbol_char(char c);  /* may c appear in a symbol name? */
void asm_strip_comment(char* s);
/* Splits on commas that are outside quotes and parentheses. Returns the
 * operand count, or -1 if there are more than `max`. */
int asm_split_operands(char* s, char** out, int max);
int asm_eval(Assembler* as, const char* text, ExprValue* out);
bool asm_is_register(const char* text, RegClass cls);
int asm_parse_register(Assembler* as, const char* text, RegClass cls,
                       uint32_t* out);
/* "imm(reg)" or "(reg)": sets *is_mem and fills offset/base; a bad name
 * where only a base register fits ("0(s12)") is an error. Anything else (a
 * bare label or number, an expression) leaves *is_mem false. */
int asm_parse_mem_operand(Assembler* as, const char* text, int32_t* offset,
                          uint32_t* base, bool* is_mem);
/* Decodes a double-quoted string literal with C escapes into out. */
int asm_parse_string(Assembler* as, const char* text, char* out, size_t cap,
                     size_t* len);
Symbol* asm_find_symbol(Assembler* as, const char* name);
/* Records `status` and its message (with the line number); returns status
 * so callers can `return asm_error(...)`. */
int asm_error(Assembler* as, int status, const char* fmt, ...);
/* Prints a warning to stderr (pass 2 only, so each is reported once). */
void asm_warn(Assembler* as, const char* fmt, ...);

/* ---- assembler.c ---- */
/* Binds pending labels to the current address. */
int asm_bind_labels(Assembler* as);
/* Pads the location counter to an even address (an instruction never
 * starts at an odd one) and binds pending labels there. */
int asm_align_code(Assembler* as);

/* ---- asm_instr.c ---- */
/* Assembles one instruction or pseudo-instruction at as->addr. */
int asm_instruction(Assembler* as, const char* mnemonic, char** ops, int n);

#endif /* ASM_INTERNAL_H */
