#include "assembler.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asm_internal.h"

#define MAX_LINE_LEN 4096

/*
 * Layout: everything is placed in source order in one flat address space
 * starting at 0, exactly like the original assembler. Section directives
 * (.text/.data/...) are accepted but do not move anything; the only thing
 * they decide is the entry point when there is no "main" label: execution
 * then starts at the first instruction written inside a .text section (so
 * a program that puts .data first and has no main still runs its code).
 */

typedef struct {
    char* text;
    int lineno;
} SrcLine;

/* ------------------------------------------------------------------ */
/* Source and symbols                                                 */
/* ------------------------------------------------------------------ */

static AsmStatus read_source(const char* filename, SrcLine** out, int* count,
                             AsmError* err) {
    FILE* f = fopen(filename, "r");
    if (!f) {
        err->line_number = 0;
        snprintf(err->message, sizeof(err->message), "could not open '%s'",
                 filename);
        return ASM_ERR_IO;
    }
    SrcLine* lines = NULL;
    int n = 0, capacity = 0, lineno = 0;
    char raw[MAX_LINE_LEN];
    while (fgets(raw, sizeof(raw), f)) {
        lineno++;
        size_t len = strlen(raw);
        if (len == sizeof(raw) - 1 && raw[len - 1] != '\n' && !feof(f)) {
            fclose(f);
            free(lines);
            err->line_number = lineno;
            snprintf(err->message, sizeof(err->message),
                     "line longer than %d characters", MAX_LINE_LEN - 2);
            return ASM_ERR_TOO_MANY_LINES;
        }
        if (n == capacity) {
            capacity = capacity ? capacity * 2 : 256;
            lines = realloc(lines, (size_t)capacity * sizeof(*lines));
        }
        lines[n].text = malloc(len + 1);
        memcpy(lines[n].text, raw, len + 1);
        lines[n].lineno = lineno;
        n++;
    }
    fclose(f);
    *out = lines;
    *count = n;
    return ASM_OK;
}

int asm_bind_labels(Assembler* as) {
    for (int i = 0; i < as->npending; i++) {
        Symbol* s = &as->symbols[as->pending[i]];
        if (as->pass == 1) {
            s->value = as->addr;
        } else if (s->value != as->addr) {
            /* the layout depended on a value that pass 1 did not know */
            as->npending = 0;
            return asm_error(as, ASM_ERR_SYNTAX,
                             "label '%s' moved between passes (a size or "
                             "alignment uses a symbol defined later)",
                             s->name);
        }
    }
    as->npending = 0;
    return ASM_OK;
}

int asm_align_code(Assembler* as) {
    while (as->addr % 4 != 0) {
        if (as->pass == 2 &&
            memory_write_byte(as->mem, as->addr, 0) != MEM_OK) {
            return asm_error(as, ASM_ERR_MEMORY,
                             "program too large for memory");
        }
        as->addr++;
    }
    if (as->addr > as->end) as->end = as->addr;
    return asm_bind_labels(as);
}

/* Labels are created in pass 1; in both passes they wait in `pending` until
 * the next byte is emitted (pass 2 then checks they land where pass 1 put
 * them). Constants are (re)evaluated in both passes. */
static int define_symbol(Assembler* as, const char* name, uint32_t value,
                         bool constant) {
    if (strlen(name) >= sizeof(as->symbols[0].name)) {
        return asm_error(as, ASM_ERR_SYNTAX, "symbol name too long: '%s'",
                         name);
    }
    if (!constant &&
        as->npending == (int)(sizeof(as->pending) / sizeof(as->pending[0]))) {
        int st = asm_bind_labels(as);
        if (st != ASM_OK) return st;
    }
    Symbol* s = asm_find_symbol(as, name);
    if (as->pass == 2) {
        if (s && s->is_constant) s->value = value;
        if (s && !s->is_constant)
            as->pending[as->npending++] = (int)(s - as->symbols);
        return ASM_OK;
    }
    if (s) {
        if (constant && s->is_constant) { /* .set may redefine */
            s->value = value;
            return ASM_OK;
        }
        return asm_error(as, ASM_ERR_DUPLICATE_SYMBOL, "duplicate label '%s'",
                         name);
    }
    if (as->nsymbols == as->symbol_capacity) {
        as->symbol_capacity =
            as->symbol_capacity ? as->symbol_capacity * 2 : 128;
        as->symbols = realloc(
            as->symbols, (size_t)as->symbol_capacity * sizeof(*as->symbols));
    }
    s = &as->symbols[as->nsymbols++];
    snprintf(s->name, sizeof(s->name), "%s", name);
    s->value = value;
    s->is_constant = constant;
    if (!constant) as->pending[as->npending++] = as->nsymbols - 1;
    return ASM_OK;
}

/* ------------------------------------------------------------------ */
/* Emitting data                                                      */
/* ------------------------------------------------------------------ */

static int emit_byte(Assembler* as, uint8_t b) {
    if (as->npending) {
        int st = asm_bind_labels(as);
        if (st != ASM_OK) return st;
    }
    if (as->pass == 2 && memory_write_byte(as->mem, as->addr, b) != MEM_OK) {
        return asm_error(as, ASM_ERR_MEMORY,
                         "data directive writes past end of memory");
    }
    as->addr++;
    if (as->addr > as->end) as->end = as->addr;
    return ASM_OK;
}

/* little-endian, like every multi-byte value in the simulated memory */
static int emit_value(Assembler* as, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; i++) {
        int st = emit_byte(as, (uint8_t)(v >> (8 * i)));
        if (st != ASM_OK) return st;
    }
    return ASM_OK;
}

/* A count/size operand: must be a constant known when it is reached. */
static int constant_operand(Assembler* as, const char* text, int64_t* out) {
    ExprValue v;
    as->strict = true;
    int st = asm_eval(as, text, &v);
    as->strict = false;
    if (st != ASM_OK) return st;
    *out = v.value;
    return ASM_OK;
}

/* Fails at once if `count` items of `size` bytes do not fit in memory, so
 * that a huge count is an error instead of a very long loop in pass 1 (the
 * only pass that does not write memory). */
static int check_room(Assembler* as, uint64_t count, int size) {
    uint64_t room = as->addr < as->mem->size ? as->mem->size - as->addr : 0;
    if (count > room / (uint64_t)size) {
        return asm_error(as, ASM_ERR_MEMORY,
                         "data directive writes past end of memory");
    }
    return ASM_OK;
}

/* Pads with `fill` up to the next multiple of `boundary`. */
static int align_to(Assembler* as, uint32_t boundary, uint8_t fill) {
    uint32_t padding = (boundary - as->addr % boundary) % boundary;
    int st = check_room(as, padding, 1);
    for (uint32_t i = 0; st == ASM_OK && i < padding; i++) {
        st = emit_byte(as, fill);
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* Directives                                                         */
/* ------------------------------------------------------------------ */

typedef int (*DirectiveFn)(Assembler* as, const char* name, char** op, int n);

static int d_ignore(Assembler* as, const char* name, char** op, int n) {
    (void)as, (void)name, (void)op, (void)n;
    return ASM_OK; /* .globl, .type, ...: no effect in a flat image */
}

static int d_section(Assembler* as, const char* name, char** op, int n) {
    const char* section = name;
    if (strcmp(name, ".section") == 0) {
        if (n < 1) return asm_error(as, ASM_ERR_SYNTAX, "expected a section");
        section = op[0];
    }
    /* a label just before a section switch ends what came before it
     * ("msg_end:" after a string), so it is bound here and not after the
     * padding that word-aligns the next instruction */
    int st = asm_bind_labels(as);
    if (st != ASM_OK) return st;
    as->in_text = strncmp(section, ".text", 5) == 0;
    return ASM_OK;
}

/* The first ':' outside a character or string literal, or NULL. */
static char* find_colon(char* s) {
    char quote = 0;
    for (; *s; s++) {
        if (quote) {
            if (*s == '\\' && s[1]) {
                s++;
            } else if (*s == quote) {
                quote = 0;
            }
        } else if (*s == '"' || *s == '\'') {
            quote = *s;
        } else if (*s == ':') {
            return s;
        }
    }
    return NULL;
}

/* RARS's "value : count" as the only operand stores `count` copies of the
 * value: cuts op[0] down to the value and returns the count (else 1). */
static int repeat_count(Assembler* as, char** op, int n, int size,
                        int64_t* count) {
    *count = 1;
    char* colon = n == 1 ? find_colon(op[0]) : NULL;
    if (!colon) return ASM_OK;
    *colon = '\0';
    op[0] = asm_trim(op[0]);
    int st = constant_operand(as, asm_trim(colon + 1), count);
    if (st != ASM_OK) return st;
    if (*count <= 0) {
        return asm_error(as, ASM_ERR_BAD_OPERAND,
                         "repeat count %lld is not positive",
                         (long long)*count);
    }
    return check_room(as, (uint64_t)*count, size);
}

/* .byte/.half/.word/.dword v1, v2, ... (values may be labels) */
static int d_integer(Assembler* as, const char* name, char** op, int n) {
    int bytes = 4;
    if (!strcmp(name, ".byte")) bytes = 1;
    if (!strcmp(name, ".half") || !strcmp(name, ".short") ||
        !strcmp(name, ".2byte")) {
        bytes = 2;
    }
    if (!strcmp(name, ".dword") || !strcmp(name, ".8byte") ||
        !strcmp(name, ".quad")) {
        bytes = 8;
    }
    if (n == 0) return asm_error(as, ASM_ERR_SYNTAX, "%s needs values", name);
    int64_t count;
    int st = repeat_count(as, op, n, bytes, &count);
    for (int i = 0; st == ASM_OK && i < n; i++) {
        ExprValue v;
        st = asm_eval(as, op[i], &v);
        for (int64_t k = 0; st == ASM_OK && k < count; k++) {
            st = emit_value(as, (uint64_t)v.value, bytes);
        }
    }
    return st;
}

/* .float / .double v1, v2, ... (decimal, hex float, inf, nan) */
static int d_float(Assembler* as, const char* name, char** op, int n) {
    bool dbl = strcmp(name, ".double") == 0;
    if (n == 0) return asm_error(as, ASM_ERR_SYNTAX, "%s needs values", name);
    int64_t count;
    int st = repeat_count(as, op, n, dbl ? 8 : 4, &count);
    for (int i = 0; st == ASM_OK && i < n; i++) {
        char* end;
        uint64_t bits = 0;
        if (dbl) {
            double d = strtod(op[i], &end);
            memcpy(&bits, &d, sizeof(d));
        } else {
            float f = strtof(op[i], &end);
            uint32_t b;
            memcpy(&b, &f, sizeof(b));
            bits = b;
        }
        if (end == op[i] || *end != '\0') {
            return asm_error(as, ASM_ERR_BAD_OPERAND,
                             "'%s' is not a floating-point number", op[i]);
        }
        for (int64_t k = 0; st == ASM_OK && k < count; k++) {
            st = emit_value(as, bits, dbl ? 8 : 4);
        }
    }
    return st;
}

/* .ascii "..." (no terminator), .asciz/.string "..." (NUL-terminated) */
static int d_string(Assembler* as, const char* name, char** op, int n) {
    bool terminate = strcmp(name, ".ascii") != 0;
    if (n == 0) return asm_error(as, ASM_ERR_SYNTAX, "%s needs a string", name);
    for (int i = 0; i < n; i++) {
        char buf[MAX_LINE_LEN];
        size_t len;
        int st = asm_parse_string(as, op[i], buf, sizeof(buf), &len);
        for (size_t k = 0; st == ASM_OK && k < len; k++) {
            st = emit_byte(as, (uint8_t)buf[k]);
        }
        if (st == ASM_OK && terminate) st = emit_byte(as, 0);
        if (st != ASM_OK) return st;
    }
    return ASM_OK;
}

/* .space/.zero/.skip count [, fill] */
static int d_space(Assembler* as, const char* name, char** op, int n) {
    if (n < 1 || n > 2) {
        return asm_error(as, ASM_ERR_SYNTAX, "expected '%s count[, fill]'",
                         name);
    }
    int64_t count, fill = 0;
    int st = constant_operand(as, op[0], &count);
    if (st == ASM_OK && n == 2) st = constant_operand(as, op[1], &fill);
    if (st != ASM_OK) return st;
    if (count < 0) {
        return asm_error(as, ASM_ERR_BAD_OPERAND, "negative size %lld",
                         (long long)count);
    }
    st = check_room(as, (uint64_t)count, 1);
    for (int64_t i = 0; st == ASM_OK && i < count; i++) {
        st = emit_byte(as, (uint8_t)fill);
    }
    return st;
}

/* .align n pads to a multiple of n BYTES -- the original assembler's
 * documented meaning (GNU and RARS read it as 2^n). .balign n is the same
 * thing under its unambiguous name; .p2align n aligns to 2^n. */
static int d_align(Assembler* as, const char* name, char** op, int n) {
    if (n < 1 || n > 2) {
        return asm_error(as, ASM_ERR_SYNTAX, "expected '%s n[, fill]'", name);
    }
    int64_t value, fill = 0;
    int st = constant_operand(as, op[0], &value);
    if (st == ASM_OK && n == 2) st = constant_operand(as, op[1], &fill);
    if (st != ASM_OK) return st;
    if (strcmp(name, ".p2align") == 0) {
        if (value < 0 || value > 16) {
            return asm_error(as, ASM_ERR_BAD_OPERAND, ".p2align expects 0..16");
        }
        value = 1LL << value;
    } else if (value <= 0) {
        return asm_error(as, ASM_ERR_SYNTAX, "%s expects a positive integer",
                         name);
    } else if (value > UINT32_MAX) {
        return asm_error(as, ASM_ERR_BAD_OPERAND, "%s %lld is too large", name,
                         (long long)value);
    }
    return align_to(as, (uint32_t)value, (uint8_t)fill);
}

/* .equ/.set/.eqv name, value */
static int d_equ(Assembler* as, const char* name, char** op, int n) {
    if (n != 2) {
        return asm_error(as, ASM_ERR_SYNTAX, "expected '%s name, value'", name);
    }
    if (!asm_symbol_start(op[0][0])) {
        return asm_error(as, ASM_ERR_SYNTAX, "bad symbol name '%s'", op[0]);
    }
    ExprValue v;
    int st = asm_eval(as, op[1], &v);
    if (st != ASM_OK) return st;
    return define_symbol(as, op[0], (uint32_t)v.value, true);
}

static const struct {
    const char* name;
    DirectiveFn fn;
} directives[] = {
    {".text", d_section},    {".data", d_section},     {".rodata", d_section},
    {".bss", d_section},     {".sdata", d_section},    {".sbss", d_section},
    {".section", d_section}, {".globl", d_ignore},     {".global", d_ignore},
    {".local", d_ignore},    {".weak", d_ignore},      {".type", d_ignore},
    {".size", d_ignore},     {".file", d_ignore},      {".ident", d_ignore},
    {".option", d_ignore},   {".attribute", d_ignore}, {".extern", d_ignore},
    {".byte", d_integer},    {".half", d_integer},     {".short", d_integer},
    {".2byte", d_integer},   {".word", d_integer},     {".long", d_integer},
    {".4byte", d_integer},   {".dword", d_integer},    {".8byte", d_integer},
    {".quad", d_integer},    {".float", d_float},      {".single", d_float},
    {".double", d_float},    {".ascii", d_string},     {".asciz", d_string},
    {".string", d_string},   {".space", d_space},      {".zero", d_space},
    {".skip", d_space},      {".align", d_align},      {".balign", d_align},
    {".p2align", d_align},   {".equ", d_equ},          {".set", d_equ},
    {".eqv", d_equ},
};

static int directive(Assembler* as, const char* name, char** op, int n) {
    for (size_t i = 0; i < sizeof(directives) / sizeof(directives[0]); i++) {
        if (strcmp(name, directives[i].name) == 0) {
            return directives[i].fn(as, name, op, n);
        }
    }
    if (strncmp(name, ".cfi_", 5) == 0) return ASM_OK; /* compiler output */
    return asm_error(as, ASM_ERR_UNKNOWN_MNEMONIC,
                     "unknown instruction or directive '%s'", name);
}

/* ------------------------------------------------------------------ */
/* Lines                                                              */
/* ------------------------------------------------------------------ */

/* If s starts with a label "name:" (blanks may come before the colon, as
 * in the handout and RARS), returns the colon, else NULL. */
static char* label_colon(char* s) {
    if (!asm_symbol_start(*s)) return NULL;
    while (asm_symbol_char(*s)) s++;
    while (*s == ' ' || *s == '\t') s++;
    return *s == ':' ? s : NULL;
}

/* Consumes any "name:" label definitions at the start of the line. */
static int take_labels(Assembler* as, char** line) {
    char* s = *line;
    for (;;) {
        while (isspace((unsigned char)*s)) s++;
        char* colon = label_colon(s);
        if (!colon) break;
        char* p = s;
        while (asm_symbol_char(*p)) p++;
        *p = '\0';
        int st = define_symbol(as, s, as->addr, false);
        if (st != ASM_OK) return st;
        s = colon + 1;
    }
    *line = s;
    return ASM_OK;
}

static int assemble_line(Assembler* as, const char* source) {
    char buf[MAX_LINE_LEN];
    snprintf(buf, sizeof(buf), "%s", source);
    asm_strip_comment(buf);

    char* s = buf;
    int st = take_labels(as, &s);
    if (st != ASM_OK) return st;
    s = asm_trim(s);
    if (*s == '\0') return ASM_OK;

    char* mnemonic = s;
    while (*s && !isspace((unsigned char)*s)) {
        *s = (char)tolower((unsigned char)*s);
        s++;
    }
    if (*s) *s++ = '\0';

    static char* ops[ASM_MAX_OPERANDS];
    int n = asm_split_operands(s, ops, ASM_MAX_OPERANDS);
    if (n < 0) return asm_error(as, ASM_ERR_SYNTAX, "too many operands");

    if (mnemonic[0] == '.') return directive(as, mnemonic, ops, n);
    return asm_instruction(as, mnemonic, ops, n);
}

AsmStatus assemble_file(const char* filename, Memory* mem, AsmResult* result,
                        AsmError* err) {
    err->line_number = 0;
    err->message[0] = '\0';

    SrcLine* lines = NULL;
    int nlines = 0;
    AsmStatus status = read_source(filename, &lines, &nlines, err);
    if (status != ASM_OK) return status;

    Assembler as;
    memset(&as, 0, sizeof(as));
    as.mem = mem;
    as.err = err;

    for (int pass = 1; pass <= 2 && status == ASM_OK; pass++) {
        as.pass = pass;
        as.addr = 0;
        as.end = 0;
        as.in_text = true;
        for (int i = 0; i < nlines && status == ASM_OK; i++) {
            as.lineno = lines[i].lineno;
            status = (AsmStatus)assemble_line(&as, lines[i].text);
        }
        if (status == ASM_OK) status = (AsmStatus)asm_bind_labels(&as);
    }

    if (status == ASM_OK) {
        /* entry: main, else _start (the GNU convention), else the first
         * instruction in a .text section, else address 0 */
        Symbol* entry = asm_find_symbol(&as, "main");
        if (!entry || entry->is_constant)
            entry = asm_find_symbol(&as, "_start");
        if (entry && !entry->is_constant) {
            result->entry_point = entry->value;
        } else {
            result->entry_point = as.have_text_start ? as.text_start : 0;
        }
        result->end = as.end;
    }

    for (int i = 0; i < nlines; i++) free(lines[i].text);
    free(lines);
    free(as.symbols);
    return status;
}
