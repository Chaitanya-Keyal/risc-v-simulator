#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "asm_internal.h"
#include "cpu_state.h"
#include "csr.h"

/* ------------------------------------------------------------------ */
/* Generic encoder -- mirrors decoder.c exactly, in reverse.          */
/* Works for ANY registered instruction (base or extension), since it */
/* only depends on the handler's fields and format.                   */
/* ------------------------------------------------------------------ */

static uint32_t encode(const InstructionHandler* h, const Fields* f) {
    uint32_t opcode = h->opcode;
    uint32_t funct3 = h->has_rm        ? f->rm
                      : h->funct3 >= 0 ? (uint32_t)h->funct3
                                       : 0;
    uint32_t funct7 = h->funct7 >= 0 ? (uint32_t)h->funct7 : 0;
    uint32_t rs2 = h->match_rs2 ? h->rs2 : f->rs2;
    uint32_t imm = (uint32_t)f->imm;
    uint32_t rd = f->rd & 0x1F, rs1 = f->rs1 & 0x1F;
    funct3 &= 0x7;
    rs2 &= 0x1F;

    switch (h->format) {
        case FMT_R:
        case FMT_R2:
            return (funct7 << 25) | (rs2 << 20) | (rs1 << 15) | (funct3 << 12) |
                   (rd << 7) | opcode;
        case FMT_R4: /* bits 26:25 = 00 selects single precision */
            return ((f->rs3 & 0x1F) << 27) | (rs2 << 20) | (rs1 << 15) |
                   (funct3 << 12) | (rd << 7) | opcode;
        case FMT_I:
        case FMT_I_LOAD:
        case FMT_I_JALR:
        case FMT_FENCE:
            return ((imm & 0xFFF) << 20) | (rs1 << 15) | (funct3 << 12) |
                   (rd << 7) | opcode;
        case FMT_I_SHAMT:
            return (funct7 << 25) | ((imm & 0x1F) << 20) | (rs1 << 15) |
                   (funct3 << 12) | (rd << 7) | opcode;
        case FMT_I_SYS: /* ecall/ebreak: only funct7, the rs2 field differ */
            return (funct7 << 25) | (rs2 << 20) | (funct3 << 12) | opcode;
        case FMT_CSR:
        case FMT_CSR_I: /* CSR_I keeps its 5-bit immediate in rs1 */
            return ((imm & 0xFFF) << 20) | (rs1 << 15) | (funct3 << 12) |
                   (rd << 7) | opcode;
        case FMT_S: {
            uint32_t imm11_5 = (imm >> 5) & 0x7F, imm4_0 = imm & 0x1F;
            return (imm11_5 << 25) | (rs2 << 20) | (rs1 << 15) |
                   (funct3 << 12) | (imm4_0 << 7) | opcode;
        }
        case FMT_B: {
            uint32_t b12 = (imm >> 12) & 0x1, b11 = (imm >> 11) & 0x1;
            uint32_t b10_5 = (imm >> 5) & 0x3F, b4_1 = (imm >> 1) & 0xF;
            return (b12 << 31) | (b10_5 << 25) | (rs2 << 20) | (rs1 << 15) |
                   (funct3 << 12) | (b4_1 << 8) | (b11 << 7) | opcode;
        }
        case FMT_U:
            return ((imm & 0xFFFFF) << 12) | (rd << 7) | opcode;
        case FMT_J: {
            uint32_t b20 = (imm >> 20) & 0x1, b19_12 = (imm >> 12) & 0xFF;
            uint32_t b11 = (imm >> 11) & 0x1, b10_1 = (imm >> 1) & 0x3FF;
            return (b20 << 31) | (b10_1 << 21) | (b11 << 20) | (b19_12 << 12) |
                   (rd << 7) | opcode;
        }
    }
    return 0;
}

/* Immediates that do not fit their field are truncated (as the original
 * assembler always did), but now with a warning. */
static void check_immediate(Assembler* as, const InstructionHandler* h,
                            int32_t imm) {
    int64_t lo = 0, hi = 0;
    switch (h->format) {
        case FMT_I:
        case FMT_I_LOAD:
        case FMT_I_JALR:
        case FMT_S:
            lo = -2048, hi = 2047;
            break;
        case FMT_I_SHAMT:
            lo = 0, hi = 31;
            break;
        case FMT_B:
            lo = -4096, hi = 4094;
            break;
        case FMT_J:
            lo = -(1 << 20), hi = (1 << 20) - 2;
            break;
        case FMT_U:
            lo = -(1 << 19), hi = (1 << 20) - 1;
            break;
        default:
            return;
    }
    if (imm < lo || imm > hi) {
        asm_warn(as, "immediate %d out of range for '%s' (truncated)", imm,
                 h->mnemonic);
    } else if ((h->format == FMT_B || h->format == FMT_J) && (imm & 1)) {
        asm_warn(as, "odd branch offset %d for '%s'", imm, h->mnemonic);
    }
}

/* Encodes one machine instruction at the location counter (pass 2 only)
 * and advances it by 4. */
static int emit(Assembler* as, const InstructionHandler* h, Fields f) {
    if (as->in_text && !as->have_text_start) {
        as->have_text_start = true;
        as->text_start = as->addr;
    }
    if (as->pass == 2) {
        if (isa_uses_fp(h) || (h->csr && csr_is_fp((uint32_t)f.imm & 0xFFF))) {
            as->uses_fp = true;
        }
        check_immediate(as, h, f.imm);
        if (memory_write_word(as->mem, as->addr, encode(h, &f)) != MEM_OK) {
            return asm_error(as, ASM_ERR_MEMORY,
                             "program too large for memory");
        }
    }
    as->addr += 4;
    if (as->addr > as->end) as->end = as->addr;
    return ASM_OK;
}

/* emit() by mnemonic, for pseudo-instruction expansions */
static int emit_named(Assembler* as, const char* mnemonic, Fields f) {
    const InstructionHandler* h = isa_find_by_mnemonic(mnemonic);
    if (!h) {
        return asm_error(as, ASM_ERR_UNKNOWN_MNEMONIC,
                         "pseudo-instruction needs '%s', which is not "
                         "registered",
                         mnemonic);
    }
    return emit(as, h, f);
}

static Fields fields(uint32_t rd, uint32_t rs1, uint32_t rs2, int32_t imm) {
    Fields f = {rd, rs1, rs2, 0, imm, RM_DYN};
    return f;
}

/* ------------------------------------------------------------------ */
/* Operand helpers                                                    */
/* ------------------------------------------------------------------ */

#define TRY(expr)                      \
    do {                               \
        int st_ = (expr);              \
        if (st_ != ASM_OK) return st_; \
    } while (0)

static int expect_count(Assembler* as, int n, int want, const char* syntax) {
    if (n != want) {
        return asm_error(as, ASM_ERR_SYNTAX, "expected '%s'", syntax);
    }
    return ASM_OK;
}

static int value(Assembler* as, const char* text, int32_t* out) {
    ExprValue v;
    TRY(asm_eval(as, text, &v));
    *out = (int32_t)v.value;
    return ASM_OK;
}

/* value(), and whether it is final: in pass 1 an expression that uses a
 * symbol not settled yet (defined further down) may still change, so a
 * range check on it waits for pass 2. */
static int final_value(Assembler* as, const char* text, int32_t* out,
                       bool* final) {
    ExprValue v;
    TRY(asm_eval(as, text, &v));
    *out = (int32_t)v.value;
    *final = as->pass == 2 || !v.unresolved;
    return ASM_OK;
}

/* A branch/jump target: a label becomes an offset from the instruction;
 * a plain number is taken as the offset itself (as the original assembler
 * did). */
static int target_offset(Assembler* as, const char* text, int32_t* out) {
    ExprValue v;
    TRY(asm_eval(as, text, &v));
    *out = v.uses_label ? (int32_t)(v.value - as->addr) : (int32_t)v.value;
    return ASM_OK;
}

/* Optional trailing rounding-mode operand of FP instructions. */
static int rounding_mode(Assembler* as, const char* text, uint32_t* rm) {
    int mode = rounding_mode_from_name(text);
    if (mode < 0) {
        return asm_error(as, ASM_ERR_BAD_OPERAND,
                         "'%s' is not a rounding mode (rne, rtz, rdn, rup, "
                         "rmm, dyn)",
                         text);
    }
    *rm = (uint32_t)mode;
    return ASM_OK;
}

static int csr_operand(Assembler* as, const char* text, int32_t* out) {
    int csr = csr_from_name(text);
    if (csr >= 0) {
        *out = csr;
        return ASM_OK;
    }
    if (asm_is_register(text, REG_INT) || asm_is_register(text, REG_FP)) {
        return asm_error(as, ASM_ERR_BAD_OPERAND, "'%s' is not a CSR", text);
    }
    bool final;
    TRY(final_value(as, text, out, &final));
    if (final && (*out < 0 || *out > 0xFFF)) {
        return asm_error(as, ASM_ERR_BAD_OPERAND, "'%s' is not a CSR", text);
    }
    return ASM_OK;
}

/* True if an expression names a symbol. Without one its value, and so
 * the size of what it decides, is the same in both passes. */
static bool names_symbol(const char* p) {
    while (*p) {
        if (*p == '\'') { /* a character literal such as 'a' or '\n' */
            p++;
            if (*p == '\\' && p[1]) p++;
            if (*p) p++;
            while (*p && *p != '\'') p++;
            if (*p) p++;
        } else if (isdigit((unsigned char)*p)) {
            while (asm_symbol_char(*p)) p++; /* 42, 0x1f, 0b101 */
        } else if (asm_symbol_start(*p)) {
            return true;
        } else if (strncmp(p, "%hi(", 4) == 0 || strncmp(p, "%lo(", 4) == 0) {
            p += 4;
        } else {
            p++;
        }
    }
    return false;
}

/* as a 32-bit value, so 0xfffff800 is -2048 */
static bool fits_12_bits(int64_t v) {
    return (int32_t)v >= -2048 && (int32_t)v <= 2047;
}

/* Splits pc-relative distance `delta` for auipc (hi) + a 12-bit lo part
 * (or an absolute address for lui + lo, the same arithmetic). */
static void split_pcrel(int32_t delta, int32_t* hi, int32_t* lo) {
    uint32_t upper = (((uint32_t)delta + 0x800) >> 12) & 0xFFFFF;
    *hi = (int32_t)upper;
    *lo = (int32_t)((uint32_t)delta - (upper << 12));
}

/* The load/store `h` of the address `sym` through register tmp, in two
 * instructions as RARS expands it: "auipc tmp, %pcrel_hi(sym)" and h with
 * %pcrel_lo(sym)(tmp) for a label, "lui tmp, %hi(sym)" and h with
 * %lo(sym)(tmp) for a number. Either reaches any address. */
static int symbol_access(Assembler* as, const InstructionHandler* h,
                         uint32_t data_reg, uint32_t tmp, const char* sym) {
    ExprValue v;
    int32_t hi, lo;
    TRY(asm_eval(as, sym, &v));
    if (v.uses_label) {
        split_pcrel((int32_t)((uint32_t)v.value - as->addr), &hi, &lo);
        TRY(emit_named(as, "auipc", fields(tmp, 0, 0, hi)));
    } else {
        split_pcrel((int32_t)v.value, &hi, &lo);
        TRY(emit_named(as, "lui", fields(tmp, 0, 0, hi)));
    }
    if (h->mem == MEM_STORE) return emit(as, h, fields(0, tmp, data_reg, lo));
    return emit(as, h, fields(data_reg, tmp, 0, lo));
}

/* "lw rd, addr" / "sw rs2, addr" without a base register. A constant
 * address in -2048..2047 is an offset from x0: one instruction (RARS's
 * "lw t1, -100"). An integer load of any other address goes through rd in
 * two (symbol_access); so does any address naming a symbol, which keeps the
 * size a function of the text alone, the same in both passes. Stores and FP
 * loads have no register to spare: one instruction or an error (for a
 * label raised in pass 2, as pass 1 cannot tell a label from a constant
 * defined further down). */
static int absolute_access(Assembler* as, const InstructionHandler* h,
                           uint32_t reg, const char* text, const char* syntax) {
    bool through_rd = h->mem == MEM_LOAD && h->rd_class == REG_INT;
    if (through_rd && names_symbol(text)) {
        return symbol_access(as, h, reg, reg, text);
    }
    ExprValue v;
    TRY(asm_eval(as, text, &v));
    if (v.uses_label || !fits_12_bits(v.value)) {
        if (through_rd) return symbol_access(as, h, reg, reg, text);
        if (as->pass == 2 || !v.uses_label) {
            return asm_error(as, ASM_ERR_SYNTAX, "expected '%s'", syntax);
        }
    }
    int32_t addr = (int32_t)v.value;
    if (h->mem == MEM_STORE) return emit(as, h, fields(0, 0, reg, addr));
    return emit(as, h, fields(reg, 0, 0, addr));
}

/* "rs" or "offset(rs)": the target of jalr and jr with one operand */
static int jump_base(Assembler* as, const char* text, int32_t* offset,
                     uint32_t* base) {
    bool is_mem;
    *offset = 0;
    TRY(asm_parse_mem_operand(as, text, offset, base, &is_mem));
    if (is_mem) return ASM_OK;
    return asm_parse_register(as, text, REG_INT, base);
}

/* A fence predecessor or successor set: a number 0..15 (RARS) or some of
 * the letters i, o, r, w in that order (GNU: "rw", "iorw"). */
static int fence_set(Assembler* as, const char* text, int32_t* out) {
    static const char letters[] = "iorw"; /* bits 3..0 */
    size_t len = strspn(text, letters);
    bool ok;
    if (len > 0 && text[len] == '\0') {
        int last = -1;
        ok = true;
        *out = 0;
        for (const char* p = text; *p && ok; p++) {
            int bit = (int)(strchr(letters, *p) - letters);
            ok = bit > last;
            last = bit;
            *out |= 8 >> bit;
        }
    } else {
        bool final;
        TRY(final_value(as, text, out, &final));
        ok = !final || (*out >= 0 && *out <= 15);
    }
    if (ok) return ASM_OK;
    return asm_error(as, ASM_ERR_BAD_OPERAND,
                     "'%s' is not a fence set (0..15, or i, o, r, w in that "
                     "order)",
                     text);
}

/* ------------------------------------------------------------------ */
/* Registered (real) instructions                                     */
/* ------------------------------------------------------------------ */

static int real_instruction(Assembler* as, const InstructionHandler* h,
                            char** op, int n) {
    Fields f = fields(0, 0, 0, 0);
    bool is_mem;

    switch (h->format) {
        case FMT_R:
        case FMT_R2:
        case FMT_R4: {
            int regs = h->format == FMT_R2 ? 2 : h->format == FMT_R ? 3 : 4;
            const char* syntax = regs == 2   ? "rd, rs1"
                                 : regs == 3 ? "rd, rs1, rs2"
                                             : "rd, rs1, rs2, rs3";
            if (n != regs && !(h->has_rm && n == regs + 1)) {
                return asm_error(as, ASM_ERR_SYNTAX, "expected '%s%s'", syntax,
                                 h->has_rm ? "[, rm]" : "");
            }
            TRY(asm_parse_register(as, op[0], h->rd_class, &f.rd));
            TRY(asm_parse_register(as, op[1], h->rs1_class, &f.rs1));
            if (regs >= 3) {
                TRY(asm_parse_register(as, op[2], h->rs2_class, &f.rs2));
            }
            if (regs == 4) {
                TRY(asm_parse_register(as, op[3], h->rs3_class, &f.rs3));
            }
            if (n == regs + 1) TRY(rounding_mode(as, op[regs], &f.rm));
            return emit(as, h, f);
        }

        case FMT_I:
        case FMT_I_SHAMT:
            TRY(expect_count(as, n, 3, "rd, rs1, imm"));
            TRY(asm_parse_register(as, op[0], h->rd_class, &f.rd));
            TRY(asm_parse_register(as, op[1], h->rs1_class, &f.rs1));
            TRY(value(as, op[2], &f.imm));
            return emit(as, h, f);

        case FMT_I_LOAD:
            if (n == 2) {
                TRY(asm_parse_register(as, op[0], h->rd_class, &f.rd));
                TRY(asm_parse_mem_operand(as, op[1], &f.imm, &f.rs1, &is_mem));
                if (is_mem) return emit(as, h, f);
                /* lw rd, symbol / lw rd, address / flw fd, address */
                return absolute_access(as, h, f.rd, op[1], "rd, offset(rs1)");
            } else if (n == 3) { /* flw fd, symbol, tmp */
                TRY(asm_parse_register(as, op[0], h->rd_class, &f.rd));
                uint32_t tmp;
                TRY(asm_parse_register(as, op[2], REG_INT, &tmp));
                return symbol_access(as, h, f.rd, tmp, op[1]);
            }
            return asm_error(as, ASM_ERR_SYNTAX, "expected 'rd, offset(rs1)'");

        case FMT_S:
            if (n == 2) {
                TRY(asm_parse_register(as, op[0], h->rs2_class, &f.rs2));
                TRY(asm_parse_mem_operand(as, op[1], &f.imm, &f.rs1, &is_mem));
                if (is_mem) return emit(as, h, f);
                /* sw rs2, address */
                return absolute_access(as, h, f.rs2, op[1], "rs2, offset(rs1)");
            } else if (n == 3) { /* sw rs2, symbol, tmp */
                TRY(asm_parse_register(as, op[0], h->rs2_class, &f.rs2));
                uint32_t tmp;
                TRY(asm_parse_register(as, op[2], REG_INT, &tmp));
                return symbol_access(as, h, f.rs2, tmp, op[1]);
            }
            return asm_error(as, ASM_ERR_SYNTAX, "expected 'rs2, offset(rs1)'");

        case FMT_I_JALR:
            if (n == 1) { /* jalr rs1 / jalr offset(rs1): link ra */
                f.rd = 1;
                TRY(jump_base(as, op[0], &f.imm, &f.rs1));
                return emit(as, h, f);
            }
            if (n == 3) { /* jalr rd, rs1, imm */
                TRY(asm_parse_register(as, op[0], REG_INT, &f.rd));
                TRY(asm_parse_register(as, op[1], REG_INT, &f.rs1));
                TRY(value(as, op[2], &f.imm));
                return emit(as, h, f);
            }
            TRY(expect_count(as, n, 2, "rd, offset(rs1)"));
            TRY(asm_parse_register(as, op[0], REG_INT, &f.rd));
            if (asm_is_register(op[1], REG_INT)) { /* jalr rd, rs1 */
                TRY(asm_parse_register(as, op[1], REG_INT, &f.rs1));
                return emit(as, h, f);
            }
            TRY(asm_parse_mem_operand(as, op[1], &f.imm, &f.rs1, &is_mem));
            if (!is_mem) { /* jalr rs1, imm: link ra */
                f.rs1 = f.rd;
                f.rd = 1;
                TRY(value(as, op[1], &f.imm));
            }
            return emit(as, h, f);

        case FMT_B:
            TRY(expect_count(as, n, 3, "rs1, rs2, label"));
            TRY(asm_parse_register(as, op[0], h->rs1_class, &f.rs1));
            TRY(asm_parse_register(as, op[1], h->rs2_class, &f.rs2));
            TRY(target_offset(as, op[2], &f.imm));
            return emit(as, h, f);

        case FMT_U:
            TRY(expect_count(as, n, 2, "rd, imm"));
            TRY(asm_parse_register(as, op[0], h->rd_class, &f.rd));
            TRY(value(as, op[1], &f.imm));
            return emit(as, h, f);

        case FMT_J:
            if (n == 1) { /* jal label  ==  jal ra, label */
                f.rd = 1;
                TRY(target_offset(as, op[0], &f.imm));
                return emit(as, h, f);
            }
            TRY(expect_count(as, n, 2, "rd, label"));
            TRY(asm_parse_register(as, op[0], h->rd_class, &f.rd));
            TRY(target_offset(as, op[1], &f.imm));
            return emit(as, h, f);

        case FMT_I_SYS:
            TRY(expect_count(as, n, 0, h->mnemonic));
            return emit(as, h, f);

        case FMT_CSR:
        case FMT_CSR_I:
            TRY(expect_count(
                as, n, 3,
                h->format == FMT_CSR ? "rd, csr, rs1" : "rd, csr, uimm"));
            TRY(asm_parse_register(as, op[0], REG_INT, &f.rd));
            TRY(csr_operand(as, op[1], &f.imm));
            if (h->format == FMT_CSR) {
                TRY(asm_parse_register(as, op[2], REG_INT, &f.rs1));
            } else {
                int32_t uimm;
                bool final;
                TRY(final_value(as, op[2], &uimm, &final));
                if (final && (uimm < 0 || uimm > 31)) {
                    return asm_error(as, ASM_ERR_BAD_OPERAND,
                                     "CSR immediate %d is not in 0..31", uimm);
                }
                f.rs1 = (uint32_t)uimm;
            }
            return emit(as, h, f);

        case FMT_FENCE: {
            if (h->funct3 != 0 || n == 0) { /* fence.i, or fence alone */
                TRY(expect_count(as, n, 0, h->mnemonic));
                f.imm = h->funct3 == 0 ? 0x0FF : 0; /* iorw, iorw */
                return emit(as, h, f);
            }
            /* fence pred, succ: imm[7:4] = pred, imm[3:0] = succ */
            int32_t pred, succ;
            TRY(expect_count(as, n, 2, "fence [pred, succ]"));
            TRY(fence_set(as, op[0], &pred));
            TRY(fence_set(as, op[1], &succ));
            /* 4 bits each (in pass 1 a set may not be final yet) */
            f.imm = (int32_t)((((uint32_t)pred & 0xF) << 4) |
                              ((uint32_t)succ & 0xF));
            return emit(as, h, f);
        }
    }
    return asm_error(as, ASM_ERR_SYNTAX, "unhandled instruction format");
}

/* ------------------------------------------------------------------ */
/* Pseudo-instructions                                                */
/* ------------------------------------------------------------------ */
/* Every expansion has a size that depends only on the syntax, never on
 * operand values, so pass 1 (which may not know a label yet) and pass 2
 * always agree on addresses. In particular li is always lui + addi (8
 * bytes), exactly as in the original assembler. */

/* "op rd, rs" -> real rd, a, b with rs placed by the caller's pattern */
static int pseudo_unary(Assembler* as, char** op, int n, const char* real,
                        const char* syntax, int pattern) {
    TRY(expect_count(as, n, 2, syntax));
    uint32_t rd, rs;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_parse_register(as, op[1], REG_INT, &rs));
    switch (pattern) {
        case 0: /* real rd, rs, 0 / imm */
            return emit_named(as, real, fields(rd, rs, 0, 0));
        case 1: /* real rd, x0, rs */
            return emit_named(as, real, fields(rd, 0, rs, 0));
        default: /* real rd, rs, x0 */
            return emit_named(as, real, fields(rd, rs, 0, 0));
    }
}

static int p_nop(Assembler* as, char** op, int n) {
    (void)op;
    TRY(expect_count(as, n, 0, "nop"));
    return emit_named(as, "addi", fields(0, 0, 0, 0));
}
static int p_mv(Assembler* as, char** op, int n) {
    return pseudo_unary(as, op, n, "addi", "mv rd, rs", 0);
}
static int p_not(Assembler* as, char** op, int n) {
    TRY(expect_count(as, n, 2, "not rd, rs"));
    uint32_t rd, rs;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_parse_register(as, op[1], REG_INT, &rs));
    return emit_named(as, "xori", fields(rd, rs, 0, -1));
}
static int p_neg(Assembler* as, char** op, int n) {
    return pseudo_unary(as, op, n, "sub", "neg rd, rs", 1);
}
static int p_seqz(Assembler* as, char** op, int n) {
    TRY(expect_count(as, n, 2, "seqz rd, rs"));
    uint32_t rd, rs;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_parse_register(as, op[1], REG_INT, &rs));
    return emit_named(as, "sltiu", fields(rd, rs, 0, 1));
}
static int p_snez(Assembler* as, char** op, int n) {
    return pseudo_unary(as, op, n, "sltu", "snez rd, rs", 1);
}
static int p_sltz(Assembler* as, char** op, int n) {
    return pseudo_unary(as, op, n, "slt", "sltz rd, rs", 2);
}
static int p_sgtz(Assembler* as, char** op, int n) {
    return pseudo_unary(as, op, n, "slt", "sgtz rd, rs", 1);
}

/* sgt/sgtu rd, rs, rt -> slt/sltu rd, rt, rs, and fgt.s/fge.s rd, fs, ft
 * -> flt.s/fle.s rd, ft, fs: the comparison with its sources swapped */
static int swapped_compare(Assembler* as, char** op, int n, const char* real,
                           RegClass sources, const char* syntax) {
    TRY(expect_count(as, n, 3, syntax));
    uint32_t rd, a, b;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_parse_register(as, op[1], sources, &a));
    TRY(asm_parse_register(as, op[2], sources, &b));
    return emit_named(as, real, fields(rd, b, a, 0));
}
static int p_sgt(Assembler* as, char** op, int n) {
    return swapped_compare(as, op, n, "slt", REG_INT, "sgt rd, rs, rt");
}
static int p_sgtu(Assembler* as, char** op, int n) {
    return swapped_compare(as, op, n, "sltu", REG_INT, "sgtu rd, rs, rt");
}
static int p_fgt_s(Assembler* as, char** op, int n) {
    return swapped_compare(as, op, n, "flt.s", REG_FP, "fgt.s rd, fs, ft");
}
static int p_fge_s(Assembler* as, char** op, int n) {
    return swapped_compare(as, op, n, "fle.s", REG_FP, "fge.s rd, fs, ft");
}

/* sext.b/sext.h/zext.h rd, rs -> slli rd, rs, 32 - bits ; srai/srli rd, rd,
 * 32 - bits (Zbb has single instructions for these; RV32I needs two) */
static int extend(Assembler* as, char** op, int n, const char* shift, int bits,
                  const char* syntax) {
    TRY(expect_count(as, n, 2, syntax));
    uint32_t rd, rs;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_parse_register(as, op[1], REG_INT, &rs));
    TRY(emit_named(as, "slli", fields(rd, rs, 0, 32 - bits)));
    return emit_named(as, shift, fields(rd, rd, 0, 32 - bits));
}
static int p_sext_b(Assembler* as, char** op, int n) {
    return extend(as, op, n, "srai", 8, "sext.b rd, rs");
}
static int p_sext_h(Assembler* as, char** op, int n) {
    return extend(as, op, n, "srai", 16, "sext.h rd, rs");
}
static int p_zext_h(Assembler* as, char** op, int n) {
    return extend(as, op, n, "srli", 16, "zext.h rd, rs");
}
static int p_zext_b(Assembler* as, char** op, int n) {
    TRY(expect_count(as, n, 2, "zext.b rd, rs"));
    uint32_t rd, rs;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_parse_register(as, op[1], REG_INT, &rs));
    return emit_named(as, "andi", fields(rd, rs, 0, 0xFF));
}

/* li rd, value  ->  addi rd, x0, value  when the value fits in 12 bits, as
 * RARS does (and lab sheet 4's instruction counts assume); otherwise
 * lui rd, upper ; addi rd, rd, lower. A label (li then loads its address)
 * or a constant not known yet always takes the two-instruction form, so the
 * layout only depends on values that pass 1 has settled. */
static int p_li(Assembler* as, char** op, int n) {
    TRY(expect_count(as, n, 2, "li rd, imm"));
    uint32_t rd;
    ExprValue ev;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(asm_eval(as, op[1], &ev));
    int32_t v = (int32_t)ev.value;
    if (!ev.uses_label && !ev.unresolved && v >= -2048 && v <= 2047) {
        return emit_named(as, "addi", fields(rd, 0, 0, v));
    }
    uint32_t upper = (((uint32_t)v + 0x800) >> 12) & 0xFFFFF;
    int32_t lower = (int32_t)((uint32_t)v - (upper << 12));
    TRY(emit_named(as, "lui", fields(rd, 0, 0, (int32_t)upper)));
    return emit_named(as, "addi", fields(rd, rd, 0, lower));
}

/* la rd, symbol  ->  lui rd, %hi(symbol) ; addi rd, rd, %lo(symbol): the
 * absolute address, as the reference implementation assembles it (RARS
 * uses auipc; at a load address of 0 both give the same value, but the
 * instruction words differ, which a program reading its own code sees). */
static int p_la(Assembler* as, char** op, int n) {
    TRY(expect_count(as, n, 2, "la rd, symbol"));
    uint32_t rd;
    int32_t v, hi, lo;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(value(as, op[1], &v));
    split_pcrel(v, &hi, &lo);
    TRY(emit_named(as, "lui", fields(rd, 0, 0, hi)));
    return emit_named(as, "addi", fields(rd, rd, 0, lo));
}

static int jump_to(Assembler* as, char** op, int n, uint32_t link,
                   const char* syntax) {
    TRY(expect_count(as, n, 1, syntax));
    int32_t off;
    TRY(target_offset(as, op[0], &off));
    return emit_named(as, "jal", fields(link, 0, 0, off));
}
static int p_j(Assembler* as, char** op, int n) {
    return jump_to(as, op, n, 0, "j label");
}
static int p_b(Assembler* as, char** op, int n) { /* RARS's name for j */
    return jump_to(as, op, n, 0, "b label");
}
/* call/tail use a single jal: the whole 1 MB address space is reachable */
static int p_call(Assembler* as, char** op, int n) {
    return jump_to(as, op, n, 1, "call label");
}
static int p_tail(Assembler* as, char** op, int n) {
    return jump_to(as, op, n, 0, "tail label");
}
/* jr rs / jr offset(rs) / jr rs, imm  ->  jalr x0, offset(rs) */
static int p_jr(Assembler* as, char** op, int n) {
    uint32_t rs;
    int32_t off;
    if (n == 1) {
        TRY(jump_base(as, op[0], &off, &rs));
    } else {
        TRY(expect_count(as, n, 2, "jr rs[, imm]"));
        TRY(asm_parse_register(as, op[0], REG_INT, &rs));
        TRY(value(as, op[1], &off));
    }
    return emit_named(as, "jalr", fields(0, rs, 0, off));
}
static int p_ret(Assembler* as, char** op, int n) {
    (void)op;
    TRY(expect_count(as, n, 0, "ret"));
    return emit_named(as, "jalr", fields(0, 1, 0, 0));
}

/* Branch pseudos. swap: compare in the other order (bgt a, b == blt b, a);
 * zero: compare with x0, on the side given by zero_first. */
static int branch(Assembler* as, char** op, int n, const char* real, bool zero,
                  bool zero_first, bool swap, const char* syntax) {
    TRY(expect_count(as, n, zero ? 2 : 3, syntax));
    uint32_t a, b = 0;
    int32_t off;
    TRY(asm_parse_register(as, op[0], REG_INT, &a));
    if (!zero) TRY(asm_parse_register(as, op[1], REG_INT, &b));
    TRY(target_offset(as, op[zero ? 1 : 2], &off));
    if (zero && zero_first) {
        b = a;
        a = 0;
    }
    if (swap) {
        uint32_t t = a;
        a = b;
        b = t;
    }
    return emit_named(as, real, fields(0, a, b, off));
}
static int p_beqz(Assembler* as, char** op, int n) {
    return branch(as, op, n, "beq", true, false, false, "beqz rs, label");
}
static int p_bnez(Assembler* as, char** op, int n) {
    return branch(as, op, n, "bne", true, false, false, "bnez rs, label");
}
static int p_blez(Assembler* as, char** op, int n) {
    return branch(as, op, n, "bge", true, true, false, "blez rs, label");
}
static int p_bgez(Assembler* as, char** op, int n) {
    return branch(as, op, n, "bge", true, false, false, "bgez rs, label");
}
static int p_bltz(Assembler* as, char** op, int n) {
    return branch(as, op, n, "blt", true, false, false, "bltz rs, label");
}
static int p_bgtz(Assembler* as, char** op, int n) {
    return branch(as, op, n, "blt", true, true, false, "bgtz rs, label");
}
static int p_bgt(Assembler* as, char** op, int n) {
    return branch(as, op, n, "blt", false, false, true, "bgt rs, rt, label");
}
static int p_ble(Assembler* as, char** op, int n) {
    return branch(as, op, n, "bge", false, false, true, "ble rs, rt, label");
}
static int p_bgtu(Assembler* as, char** op, int n) {
    return branch(as, op, n, "bltu", false, false, true, "bgtu rs, rt, label");
}
static int p_bleu(Assembler* as, char** op, int n) {
    return branch(as, op, n, "bgeu", false, false, true, "bleu rs, rt, label");
}

/* fmv.s / fabs.s / fneg.s fd, fs  ->  fsgnj[x|n].s fd, fs, fs */
static int fp_sign(Assembler* as, char** op, int n, const char* real,
                   const char* syntax) {
    TRY(expect_count(as, n, 2, syntax));
    uint32_t rd, rs;
    TRY(asm_parse_register(as, op[0], REG_FP, &rd));
    TRY(asm_parse_register(as, op[1], REG_FP, &rs));
    return emit_named(as, real, fields(rd, rs, rs, 0));
}
static int p_fmv_s(Assembler* as, char** op, int n) {
    return fp_sign(as, op, n, "fsgnj.s", "fmv.s fd, fs");
}
static int p_fabs_s(Assembler* as, char** op, int n) {
    return fp_sign(as, op, n, "fsgnjx.s", "fabs.s fd, fs");
}
static int p_fneg_s(Assembler* as, char** op, int n) {
    return fp_sign(as, op, n, "fsgnjn.s", "fneg.s fd, fs");
}

/* CSR shorthands -------------------------------------------------------- */

static int csr_insn(Assembler* as, const char* real, uint32_t rd, int32_t csr,
                    uint32_t rs1) {
    Fields f = fields(rd, rs1, 0, csr);
    return emit_named(as, real, f);
}

/* csrr rd, csr */
static int p_csrr(Assembler* as, char** op, int n) {
    TRY(expect_count(as, n, 2, "csrr rd, csr"));
    uint32_t rd;
    int32_t csr;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    TRY(csr_operand(as, op[1], &csr));
    return csr_insn(as, "csrrs", rd, csr, 0);
}

/* csrw/csrs/csrc csr, rs and csrwi/csrsi/csrci csr, uimm. RARS writes the
 * register forms the other way round (csrw rs, csr); a register first and
 * no register second can only mean that order. */
static int csr_write_form(Assembler* as, char** op, int n, const char* real,
                          bool immediate) {
    TRY(expect_count(as, n, 2, immediate ? "csr, uimm" : "csr, rs"));
    int32_t csr;
    uint32_t src;
    bool rars_order = !immediate && asm_is_register(op[0], REG_INT) &&
                      !asm_is_register(op[1], REG_INT);
    TRY(csr_operand(as, op[rars_order ? 1 : 0], &csr));
    if (immediate) {
        int32_t v;
        TRY(value(as, op[1], &v));
        src = (uint32_t)v & 0x1F;
    } else {
        TRY(asm_parse_register(as, op[rars_order ? 0 : 1], REG_INT, &src));
    }
    return csr_insn(as, real, 0, csr, src);
}
static int p_csrw(Assembler* as, char** op, int n) {
    return csr_write_form(as, op, n, "csrrw", false);
}
static int p_csrs(Assembler* as, char** op, int n) {
    return csr_write_form(as, op, n, "csrrs", false);
}
static int p_csrc(Assembler* as, char** op, int n) {
    return csr_write_form(as, op, n, "csrrc", false);
}
static int p_csrwi(Assembler* as, char** op, int n) {
    return csr_write_form(as, op, n, "csrrwi", true);
}
static int p_csrsi(Assembler* as, char** op, int n) {
    return csr_write_form(as, op, n, "csrrsi", true);
}
static int p_csrci(Assembler* as, char** op, int n) {
    return csr_write_form(as, op, n, "csrrci", true);
}

/* rdcycle rd etc., and frcsr/frrm/frflags rd: read a CSR */
static int read_csr(Assembler* as, char** op, int n, int32_t csr,
                    const char* syntax) {
    TRY(expect_count(as, n, 1, syntax));
    uint32_t rd;
    TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    return csr_insn(as, "csrrs", rd, csr, 0);
}
static int p_rdcycle(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, 0xC00, "rdcycle rd");
}
static int p_rdtime(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, 0xC01, "rdtime rd");
}
static int p_rdinstret(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, 0xC02, "rdinstret rd");
}
static int p_rdcycleh(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, 0xC80, "rdcycleh rd");
}
static int p_rdtimeh(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, 0xC81, "rdtimeh rd");
}
static int p_rdinstreth(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, 0xC82, "rdinstreth rd");
}
static int p_frcsr(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, CSR_FCSR, "frcsr rd");
}
static int p_frsr(Assembler* as, char** op, int n) { /* older frcsr */
    return read_csr(as, op, n, CSR_FCSR, "frsr rd");
}
static int p_frrm(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, CSR_FRM, "frrm rd");
}
static int p_frflags(Assembler* as, char** op, int n) {
    return read_csr(as, op, n, CSR_FFLAGS, "frflags rd");
}

/* fscsr/fsrm/fsflags [rd,] rs and fsrmi/fsflagsi [rd,] uimm: swap a CSR */
static int swap_csr(Assembler* as, char** op, int n, int32_t csr,
                    bool immediate, const char* syntax) {
    if (n != 1 && n != 2) {
        return asm_error(as, ASM_ERR_SYNTAX, "expected '%s'", syntax);
    }
    uint32_t rd = 0, src;
    if (n == 2) TRY(asm_parse_register(as, op[0], REG_INT, &rd));
    if (immediate) {
        int32_t v;
        TRY(value(as, op[n - 1], &v));
        src = (uint32_t)v & 0x1F;
    } else {
        TRY(asm_parse_register(as, op[n - 1], REG_INT, &src));
    }
    return csr_insn(as, immediate ? "csrrwi" : "csrrw", rd, csr, src);
}
static int p_fscsr(Assembler* as, char** op, int n) {
    return swap_csr(as, op, n, CSR_FCSR, false, "fscsr [rd,] rs");
}
static int p_fssr(Assembler* as, char** op, int n) { /* older fscsr */
    return swap_csr(as, op, n, CSR_FCSR, false, "fssr [rd,] rs");
}
static int p_fsrm(Assembler* as, char** op, int n) {
    return swap_csr(as, op, n, CSR_FRM, false, "fsrm [rd,] rs");
}
static int p_fsflags(Assembler* as, char** op, int n) {
    return swap_csr(as, op, n, CSR_FFLAGS, false, "fsflags [rd,] rs");
}
static int p_fsrmi(Assembler* as, char** op, int n) {
    return swap_csr(as, op, n, CSR_FRM, true, "fsrmi [rd,] uimm");
}
static int p_fsflagsi(Assembler* as, char** op, int n) {
    return swap_csr(as, op, n, CSR_FFLAGS, true, "fsflagsi [rd,] uimm");
}

/* unimp -> csrrw x0, cycle, x0 (0xc0001073, as the GNU assembler encodes
 * it): a write to a read-only CSR, so it is an illegal instruction */
static int p_unimp(Assembler* as, char** op, int n) {
    (void)op;
    TRY(expect_count(as, n, 0, "unimp"));
    return csr_insn(as, "csrrw", 0, 0xC00, 0);
}

/* fence.tso -> fence rw, rw with fm = 1000 (0x8330000f) */
static int p_fence_tso(Assembler* as, char** op, int n) {
    (void)op;
    TRY(expect_count(as, n, 0, "fence.tso"));
    return emit_named(as, "fence", fields(0, 0, 0, 0x833));
}

typedef struct {
    const char* name;
    int (*expand)(Assembler* as, char** op, int n);
} Pseudo;

static const Pseudo pseudos[] = {
    {"nop", p_nop},
    {"mv", p_mv},
    {"not", p_not},
    {"neg", p_neg},
    {"seqz", p_seqz},
    {"snez", p_snez},
    {"sltz", p_sltz},
    {"sgtz", p_sgtz},
    {"sgt", p_sgt},
    {"sgtu", p_sgtu},
    {"sext.b", p_sext_b},
    {"sext.h", p_sext_h},
    {"zext.b", p_zext_b},
    {"zext.h", p_zext_h},
    {"li", p_li},
    {"lla", p_la}, /* "load local address": the same expansion as la */
    {"la", p_la},
    {"j", p_j},
    {"b", p_b},
    {"jr", p_jr},
    {"ret", p_ret},
    {"call", p_call},
    {"tail", p_tail},
    {"beqz", p_beqz},
    {"bnez", p_bnez},
    {"blez", p_blez},
    {"bgez", p_bgez},
    {"bltz", p_bltz},
    {"bgtz", p_bgtz},
    {"bgt", p_bgt},
    {"ble", p_ble},
    {"bgtu", p_bgtu},
    {"bleu", p_bleu},
    {"fmv.s", p_fmv_s},
    {"fabs.s", p_fabs_s},
    {"fneg.s", p_fneg_s},
    {"fgt.s", p_fgt_s},
    {"fge.s", p_fge_s},
    {"csrr", p_csrr},
    {"csrw", p_csrw},
    {"csrs", p_csrs},
    {"csrc", p_csrc},
    {"csrwi", p_csrwi},
    {"csrsi", p_csrsi},
    {"csrci", p_csrci},
    {"rdcycle", p_rdcycle},
    {"rdtime", p_rdtime},
    {"rdinstret", p_rdinstret},
    {"rdcycleh", p_rdcycleh},
    {"rdtimeh", p_rdtimeh},
    {"rdinstreth", p_rdinstreth},
    {"frcsr", p_frcsr},
    {"frsr", p_frsr},
    {"frrm", p_frrm},
    {"frflags", p_frflags},
    {"fscsr", p_fscsr},
    {"fssr", p_fssr},
    {"fsrm", p_fsrm},
    {"fsflags", p_fsflags},
    {"fsrmi", p_fsrmi},
    {"fsflagsi", p_fsflagsi},
    {"unimp", p_unimp},
    {"fence.tso", p_fence_tso},
};

/* ------------------------------------------------------------------ */
/* Operands separated by spaces                                       */
/* ------------------------------------------------------------------ */

static bool is_operator(char c) {
    return c != '\0' && strchr("+-*/%<>&|^~", c) != NULL;
}

/* Whether the spaces between `word` (the operand so far) and `next`
 * separate two operands. They do not after an operator ("-  1", "a <<
 * 2"), nor before a binary operator with spaces of its own ("end -
 * start"). Otherwise a register ends its operand ("t0 -1", "t0 (sp)");
 * anything else does only if no operator or '(' follows, so "end -start"
 * and "8 (sp)" stay one operand, as they always assembled. */
static bool separates(const char* word, const char* next) {
    char last = word[strlen(word) - 1];
    const char* after = next + 1;
    if ((*next == '<' || *next == '>') && *after == *next) after++;
    if (is_operator(last)) return false;
    if (is_operator(*next) && *next != '~' && isspace((unsigned char)*after)) {
        return false;
    }
    if (asm_is_register(word, REG_INT) || asm_is_register(word, REG_FP)) {
        return true;
    }
    return !is_operator(*next) && *next != '(';
}

/* MARS and RARS accept operands separated by spaces alone ("li a7 4",
 * "addi t0 t0 -1", "lw t0 8(sp)"). Splits each operand at the runs of
 * spaces outside parentheses and quotes that separate() two of them. An
 * operand split there could not have been valid (unless a symbol is named
 * like a register), so programs that assembled keep their meaning.
 * Returns the operand count, or -1 if there are more than `max`. */
static int split_spaces(char** op, int n, char** out, int max) {
    int count = 0;
    for (int i = 0; i < n; i++) {
        int depth = 0;
        char quote = 0, *start = op[i];
        for (char* p = start; *p; p++) {
            if (quote) {
                if (*p == '\\' && p[1]) {
                    p++;
                } else if (*p == quote) {
                    quote = 0;
                }
                continue;
            }
            if (*p == '"' || *p == '\'') quote = *p;
            if (*p == '(') depth++;
            if (*p == ')') depth--;
            if (!isspace((unsigned char)*p) || depth > 0 || p == start) {
                continue;
            }
            char* next = p;
            while (isspace((unsigned char)*next)) next++;
            if (*next == '\0') break;
            char space = *p;
            *p = '\0';
            if (separates(start, next)) {
                if (count == max) return -1;
                out[count++] = start;
                start = next;
            } else {
                *p = space;
            }
            p = next - 1;
        }
        if (count == max) return -1;
        out[count++] = start;
    }
    return count;
}

int asm_instruction(Assembler* as, const char* mnemonic, char** ops, int n) {
    /* Instructions start at an even address even after odd-sized data,
     * and the padding happens before any pc-relative operand is computed. */
    TRY(asm_align_code(as));
    static char* split[ASM_MAX_OPERANDS];
    n = split_spaces(ops, n, split, ASM_MAX_OPERANDS);
    if (n < 0) return asm_error(as, ASM_ERR_SYNTAX, "too many operands");
    ops = split;
    for (size_t i = 0; i < sizeof(pseudos) / sizeof(pseudos[0]); i++) {
        if (strcmp(mnemonic, pseudos[i].name) == 0) {
            return pseudos[i].expand(as, ops, n);
        }
    }
    const InstructionHandler* h = isa_find_by_mnemonic(mnemonic);
    if (!h) {
        return asm_error(as, ASM_ERR_UNKNOWN_MNEMONIC,
                         "unknown instruction or directive '%s'", mnemonic);
    }
    return real_instruction(as, h, ops, n);
}
