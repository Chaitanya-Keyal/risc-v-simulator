#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "asm_internal.h"
#include "cpu_state.h"

/* ------------------------------------------------------------------ */
/* Errors and warnings                                                */
/* ------------------------------------------------------------------ */

int asm_error(Assembler* as, int status, const char* fmt, ...) {
    if (as->err) {
        as->err->line_number = as->lineno;
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(as->err->message, sizeof(as->err->message), fmt, ap);
        va_end(ap);
    }
    return status;
}

void asm_warn(Assembler* as, const char* fmt, ...) {
    if (as->pass != 2) return;
    fprintf(stderr, "warning (line %d): ", as->lineno);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

/* ------------------------------------------------------------------ */
/* Splitting lines                                                    */
/* ------------------------------------------------------------------ */

char* asm_trim(char* s) {
    while (isspace((unsigned char)*s)) s++;
    if (*s == '\0') return s;
    char* end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end)) *end-- = '\0';
    return s;
}

/* Cuts the line at the first '#' or "//" that is not inside a string or
 * character literal (so .asciz "a#b" and li t0, '#' survive). */
void asm_strip_comment(char* s) {
    char quote = 0;
    for (char* p = s; *p; p++) {
        if (quote) {
            if (*p == '\\' && p[1]) {
                p++;
            } else if (*p == quote) {
                quote = 0;
            }
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '#' || (*p == '/' && p[1] == '/')) {
            *p = '\0';
            return;
        }
    }
}

int asm_split_operands(char* s, char** out, int max) {
    s = asm_trim(s);
    if (*s == '\0') return 0;
    int n = 0, depth = 0;
    char quote = 0, *start = s;
    for (char* p = s;; p++) {
        char c = *p;
        if (quote && c != '\0') {
            if (c == '\\' && p[1]) {
                p++;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '(') {
            depth++;
        } else if (c == ')') {
            depth--;
        } else if ((c == ',' && depth <= 0) || c == '\0') {
            if (n >= max) return -1;
            *p = '\0';
            out[n++] = asm_trim(start);
            start = p + 1;
            if (c == '\0') break;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Symbols                                                            */
/* ------------------------------------------------------------------ */

Symbol* asm_find_symbol(Assembler* as, const char* name) {
    for (int i = 0; i < as->nsymbols; i++) {
        if (strcmp(as->symbols[i].name, name) == 0) return &as->symbols[i];
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Expressions                                                        */
/* ------------------------------------------------------------------ */
/* A small recursive-descent evaluator. Precedence, loosest first:
 *     |   ^   &   << >>   + -   * / %   unary - + ~
 * Operands: numbers (decimal, 0x hex, 0b binary, 0-prefixed octal),
 * character literals ('a', '\n'), symbols, parenthesised expressions, and
 * %hi(expr) / %lo(expr), which split an absolute address for lui + addi.
 * Arithmetic is on 64 bits and wraps around (INT64_MIN / -1 included).
 * Undefined symbols are tolerated in pass 1 (they read as 0): only pass 2
 * reports them, once every label is known. A symbol defined further down
 * reads as the value it got in the previous walk over the source. */

typedef struct {
    Assembler* as;
    const char* text; /* the whole expression, for messages */
    const char* p;
    int status;
    bool uses_label;
    bool unresolved;
    bool forward; /* reads a symbol defined further down */
} ExprParser;

static int64_t parse_or(ExprParser* e);

static void skip_spaces(ExprParser* e) {
    while (isspace((unsigned char)*e->p)) e->p++;
}

bool asm_symbol_start(char c) {
    return isalpha((unsigned char)c) || c == '_' || c == '.' || c == '$';
}

bool asm_symbol_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.' || c == '$';
}

static int64_t fail(ExprParser* e, int status, const char* fmt,
                    const char* arg) {
    if (e->status == ASM_OK) e->status = asm_error(e->as, status, fmt, arg);
    return 0;
}

/* An error that depends on operand values (division by zero, ...). In
 * pass 1 a symbol defined further down may not have its final value yet,
 * so such an expression is reported by pass 2 instead. */
static int64_t value_fail(ExprParser* e, const char* fmt) {
    if (e->forward && e->as->pass == 1) return 0;
    return fail(e, ASM_ERR_BAD_OPERAND, fmt, e->text);
}

/* Decodes one (possibly escaped) character at *pp and advances past it. */
static int decode_char(const char** pp) {
    const char* p = *pp;
    int c = (unsigned char)*p++;
    if (c == '\\') {
        c = (unsigned char)*p++;
        switch (c) {
            case 'n':
                c = '\n';
                break;
            case 't':
                c = '\t';
                break;
            case 'r':
                c = '\r';
                break;
            case 'a':
                c = '\a';
                break;
            case 'b':
                c = '\b';
                break;
            case 'f':
                c = '\f';
                break;
            case 'v':
                c = '\v';
                break;
            case 'x': {
                int v = 0, digits = 0;
                while (digits < 2 && isxdigit((unsigned char)*p)) {
                    v = v * 16 + (isdigit((unsigned char)*p)
                                      ? *p - '0'
                                      : tolower((unsigned char)*p) - 'a' + 10);
                    p++;
                    digits++;
                }
                c = v;
                break;
            }
            default:
                if (c >= '0' && c <= '7') { /* octal, e.g. \0 or \101 */
                    int v = c - '0', digits = 1;
                    while (digits < 3 && *p >= '0' && *p <= '7') {
                        v = v * 8 + (*p++ - '0');
                        digits++;
                    }
                    c = v;
                }
                break; /* \\ \' \" and anything else: the character itself */
        }
    }
    *pp = p;
    return c;
}

static int64_t parse_number(ExprParser* e) {
    const char* start = e->p;
    char* end;
    uint64_t v;
    if (start[0] == '0' && (start[1] == 'b' || start[1] == 'B')) {
        v = strtoull(start + 2, &end, 2);
    } else {
        v = strtoull(start, &end, 0); /* 0x.. hex, 0.. octal, else decimal */
    }
    if (asm_symbol_char(*end)) {
        return fail(e, ASM_ERR_BAD_OPERAND, "invalid number '%s'", start);
    }
    e->p = end;
    return (int64_t)v;
}

static int64_t parse_symbol(ExprParser* e) {
    Assembler* as = e->as;
    const char* start = e->p;
    while (asm_symbol_char(*e->p)) e->p++;
    size_t len = (size_t)(e->p - start);
    char name[sizeof(as->symbols[0].name)];
    if (len >= sizeof(name)) { /* longer than any symbol can be */
        if (e->status == ASM_OK) {
            e->status =
                asm_error(as, ASM_ERR_SYNTAX, "symbol name too long: '%.*s'",
                          (int)len, start);
        }
        return 0;
    }
    memcpy(name, start, len);
    name[len] = '\0';
    Symbol* s = asm_find_symbol(as, name);
    if (!s || s->defined_in != as->walk) e->forward = true;
    if (!s) {
        if (as->pass == 1 && !as->strict) { /* a label defined later */
            e->uses_label = true;
            e->unresolved = true;
            return 0;
        }
        return fail(e, ASM_ERR_UNDEFINED_SYMBOL, "undefined symbol '%s'", name);
    }
    /* pass 2 checks at the definition that this value was the final one */
    if (as->pass == 2 && s->is_constant && s->defined_in != as->walk) {
        s->used_early = true;
    }
    if (s->is_address) e->uses_label = true;
    if (s->unresolved) e->unresolved = true;
    return s->value;
}

/* %hi(x) and %lo(x): x == (%hi(x) << 12) + %lo(x), where %lo(x) is the
 * sign-extended low 12 bits and %hi(x) absorbs the borrow. */
static int64_t parse_relocation(ExprParser* e) {
    bool hi = strncmp(e->p, "%hi(", 4) == 0;
    bool lo = strncmp(e->p, "%lo(", 4) == 0;
    if (!hi && !lo) {
        return fail(e, ASM_ERR_BAD_OPERAND, "unsupported operator in '%s'",
                    e->p);
    }
    e->p += 4;
    uint32_t v = (uint32_t)parse_or(e);
    skip_spaces(e);
    if (*e->p != ')')
        return fail(e, ASM_ERR_SYNTAX, "missing ')' in '%s'", e->p);
    e->p++;
    uint32_t upper = ((v + 0x800) >> 12) & 0xFFFFF;
    if (hi) return upper;
    return (int32_t)(v - (upper << 12));
}

static int64_t parse_primary(ExprParser* e) {
    skip_spaces(e);
    char c = *e->p;
    if (c == '(') {
        e->p++;
        int64_t v = parse_or(e);
        skip_spaces(e);
        if (*e->p != ')')
            return fail(e, ASM_ERR_SYNTAX, "missing ')' in '%s'", e->p);
        e->p++;
        return v;
    }
    if (c == '%') return parse_relocation(e);
    if (c == '\'') {
        e->p++;
        int v = decode_char(&e->p);
        if (*e->p != '\'') {
            return fail(e, ASM_ERR_BAD_OPERAND, "bad character literal '%s'",
                        e->p);
        }
        e->p++;
        return v;
    }
    if (isdigit((unsigned char)c)) return parse_number(e);
    if (asm_symbol_start(c)) return parse_symbol(e);
    return fail(e, ASM_ERR_BAD_OPERAND, "expected a value at '%s'", e->p);
}

/* -v, +, - and * are done on uint64_t: signed overflow is undefined in C */
static int64_t negate(int64_t v) { return (int64_t)(0 - (uint64_t)v); }

static int64_t parse_unary(ExprParser* e) {
    skip_spaces(e);
    char c = *e->p;
    if (c == '-' || c == '+' || c == '~') {
        e->p++;
        int64_t v = parse_unary(e);
        return c == '-' ? negate(v) : c == '~' ? ~v : v;
    }
    return parse_primary(e);
}

static int64_t parse_product(ExprParser* e) {
    int64_t v = parse_unary(e);
    for (;;) {
        skip_spaces(e);
        char op = *e->p;
        if (op != '*' && op != '/' && op != '%') return v;
        if (op == '%' && isalpha((unsigned char)e->p[1])) return v;
        e->p++;
        int64_t r = parse_unary(e);
        if (op == '*') {
            v = (int64_t)((uint64_t)v * (uint64_t)r);
        } else if (r == 0) {
            v = value_fail(e, "division by zero in '%s'");
        } else if (r == -1) { /* INT64_MIN / -1 does not fit */
            v = op == '/' ? negate(v) : 0;
        } else {
            v = op == '/' ? v / r : v % r;
        }
    }
}

static int64_t parse_sum(ExprParser* e) {
    int64_t v = parse_product(e);
    for (;;) {
        skip_spaces(e);
        char op = *e->p;
        if (op != '+' && op != '-') return v;
        e->p++;
        uint64_t r = (uint64_t)parse_product(e);
        v = (int64_t)(op == '+' ? (uint64_t)v + r : (uint64_t)v - r);
    }
}

static int64_t parse_shift(ExprParser* e) {
    int64_t v = parse_sum(e);
    for (;;) {
        skip_spaces(e);
        bool left = e->p[0] == '<' && e->p[1] == '<';
        bool right = e->p[0] == '>' && e->p[1] == '>';
        if (!left && !right) return v;
        e->p += 2;
        int64_t r = parse_sum(e);
        if (r < 0) {
            v = value_fail(e, "negative shift count in '%s'");
        } else if (r > 63) { /* every bit is shifted out */
            v = left || v >= 0 ? 0 : -1;
        } else {
            v = left ? (int64_t)((uint64_t)v << r) : v >> r;
        }
    }
}

static int64_t parse_and(ExprParser* e) {
    int64_t v = parse_shift(e);
    for (skip_spaces(e); *e->p == '&'; skip_spaces(e)) {
        e->p++;
        v &= parse_shift(e);
    }
    return v;
}

static int64_t parse_xor(ExprParser* e) {
    int64_t v = parse_and(e);
    for (skip_spaces(e); *e->p == '^'; skip_spaces(e)) {
        e->p++;
        v ^= parse_and(e);
    }
    return v;
}

static int64_t parse_or(ExprParser* e) {
    int64_t v = parse_xor(e);
    for (skip_spaces(e); *e->p == '|'; skip_spaces(e)) {
        e->p++;
        v |= parse_xor(e);
    }
    return v;
}

int asm_eval(Assembler* as, const char* text, ExprValue* out) {
    ExprParser e = {as, text, text, ASM_OK, false, false, false};
    if (*text == '\0') {
        return asm_error(as, ASM_ERR_SYNTAX, "missing operand");
    }
    int64_t v = parse_or(&e);
    if (e.status != ASM_OK) return e.status;
    skip_spaces(&e);
    if (*e.p != '\0') {
        return asm_error(as, ASM_ERR_BAD_OPERAND, "invalid expression '%s'",
                         text);
    }
    out->value = v;
    out->uses_label = e.uses_label;
    out->unresolved = e.unresolved;
    return ASM_OK;
}

/* ------------------------------------------------------------------ */
/* Registers and memory operands                                      */
/* ------------------------------------------------------------------ */

bool asm_is_register(const char* text, RegClass cls) {
    return cls == REG_FP ? cpu_freg_index_from_name(text) >= 0
                         : cpu_reg_index_from_name(text) >= 0;
}

int asm_parse_register(Assembler* as, const char* text, RegClass cls,
                       uint32_t* out) {
    int idx = cls == REG_FP ? cpu_freg_index_from_name(text)
                            : cpu_reg_index_from_name(text);
    if (idx < 0) {
        return asm_error(as, ASM_ERR_BAD_OPERAND,
                         cls == REG_FP
                             ? "'%s' is not a valid floating-point register"
                             : "'%s' is not a valid register name",
                         text);
    }
    *out = (uint32_t)idx;
    return ASM_OK;
}

/* Whether the parentheses of "pre(inner)" can only hold a base register.
 * After a value ("0(s12)", "lbl(s12)", "%lo(x)(s12)") they cannot start an
 * expression, and "(name)" is one only if a symbol has that name (known
 * once pass 1 has seen every label). "(4+4)", "val+(4)" and "%lo(val)"
 * are expressions. */
static bool base_position(Assembler* as, const char* pre, const char* inner) {
    size_t len = strlen(pre);
    if (len == 0) {
        if (as->pass != 2 || !asm_symbol_start(inner[0])) return false;
        for (const char* p = inner; *p; p++) {
            if (!asm_symbol_char(*p)) return false;
        }
        return asm_find_symbol(as, inner) == NULL;
    }
    if (len >= 3 && (strcmp(pre + len - 3, "%hi") == 0 ||
                     strcmp(pre + len - 3, "%lo") == 0)) {
        return false;
    }
    char last = pre[len - 1];
    return asm_symbol_char(last) || last == ')' || last == '\'';
}

int asm_parse_mem_operand(Assembler* as, const char* text, int32_t* offset,
                          uint32_t* base, bool* is_mem) {
    *is_mem = false;
    size_t len = strlen(text);
    if (len < 3 || text[len - 1] != ')') return ASM_OK;

    /* find the '(' matching the final ')' */
    int depth = 0;
    size_t open = len;
    for (size_t i = len; i-- > 0;) {
        if (text[i] == ')') depth++;
        if (text[i] == '(' && --depth == 0) {
            open = i;
            break;
        }
    }
    if (open == len) return ASM_OK;

    char reg[64], prefix[256];
    size_t reg_len = len - open - 2;
    if (reg_len >= sizeof(reg) || open >= sizeof(prefix)) return ASM_OK;
    memcpy(reg, text + open + 1, reg_len);
    reg[reg_len] = '\0';
    char* r = asm_trim(reg);
    memcpy(prefix, text, open);
    prefix[open] = '\0';
    char* pre = asm_trim(prefix);
    if (!asm_is_register(r, REG_INT) && !base_position(as, pre, r)) {
        return ASM_OK; /* an expression */
    }

    *is_mem = true;
    int st = asm_parse_register(as, r, REG_INT, base);
    if (st != ASM_OK) return st;
    *offset = 0;
    if (*pre) {
        ExprValue v;
        st = asm_eval(as, pre, &v);
        if (st != ASM_OK) return st;
        *offset = (int32_t)v.value;
    }
    return ASM_OK;
}

/* ------------------------------------------------------------------ */
/* String literals                                                    */
/* ------------------------------------------------------------------ */

int asm_parse_string(Assembler* as, const char* text, char* out, size_t cap,
                     size_t* len) {
    if (text[0] != '"') {
        return asm_error(as, ASM_ERR_SYNTAX,
                         "expected a string literal, got '%s'", text);
    }
    const char* p = text + 1;
    size_t n = 0;
    while (*p && *p != '"') {
        int c = decode_char(&p);
        if (n < cap) out[n++] = (char)c;
    }
    if (*p != '"' || p[1] != '\0') {
        return asm_error(as, ASM_ERR_SYNTAX, "unterminated string literal %s",
                         text);
    }
    *len = n;
    return ASM_OK;
}
