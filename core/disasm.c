#include "disasm.h"

#include <stdio.h>

#include "cpu_state.h"
#include "csr.h"
#include "decoder.h"

static const char* reg_name(RegClass cls, uint32_t idx) {
    return cls == REG_FP ? cpu_freg_abi_name((int)idx)
                         : cpu_reg_abi_name((int)idx);
}

/* ", rtz" for an explicit static rounding mode; nothing for dyn */
static const char* rm_suffix(const InstructionHandler* h, const DecodedInstr* d,
                             char* buf, size_t size) {
    buf[0] = '\0';
    if (h->has_rm && d->funct3 != RM_DYN) {
        const char* name = rounding_mode_name(d->funct3);
        snprintf(buf, size, ", %s", name ? name : "?");
    }
    return buf;
}

static void csr_text(uint32_t csr, char* buf, size_t size) {
    const char* name = csr_name(csr);
    if (name) {
        snprintf(buf, size, "%s", name);
    } else {
        snprintf(buf, size, "0x%03x", csr);
    }
}

void disasm(const InstructionHandler* h, const DecodedInstr* d, uint32_t pc,
            char* buf, size_t size) {
    const char* rd = reg_name(h->rd_class, d->rd);
    const char* rs1 = reg_name(h->rs1_class, d->rs1);
    const char* rs2 = reg_name(h->rs2_class, d->rs2);
    char rm[16], csr[16];

    switch (h->format) {
        case FMT_R:
            snprintf(buf, size, "%s %s, %s, %s%s", h->mnemonic, rd, rs1, rs2,
                     rm_suffix(h, d, rm, sizeof(rm)));
            break;
        case FMT_R2:
            snprintf(buf, size, "%s %s, %s%s", h->mnemonic, rd, rs1,
                     rm_suffix(h, d, rm, sizeof(rm)));
            break;
        case FMT_R4:
            snprintf(buf, size, "%s %s, %s, %s, %s%s", h->mnemonic, rd, rs1,
                     rs2, reg_name(h->rs3_class, d->rs3),
                     rm_suffix(h, d, rm, sizeof(rm)));
            break;
        case FMT_I:
        case FMT_I_SHAMT:
            snprintf(buf, size, "%s %s, %s, %d", h->mnemonic, rd, rs1, d->imm);
            break;
        case FMT_I_LOAD:
        case FMT_I_JALR:
            snprintf(buf, size, "%s %s, %d(%s)", h->mnemonic, rd, d->imm, rs1);
            break;
        case FMT_S:
            snprintf(buf, size, "%s %s, %d(%s)", h->mnemonic, rs2, d->imm, rs1);
            break;
        case FMT_B:
            snprintf(buf, size, "%s %s, %s, 0x%x", h->mnemonic, rs1, rs2,
                     pc + (uint32_t)d->imm);
            break;
        case FMT_U:
            snprintf(buf, size, "%s %s, 0x%x", h->mnemonic, rd,
                     (uint32_t)d->imm >> 12);
            break;
        case FMT_J:
            snprintf(buf, size, "%s %s, 0x%x", h->mnemonic, rd,
                     pc + (uint32_t)d->imm);
            break;
        case FMT_CSR:
            csr_text((uint32_t)d->imm, csr, sizeof(csr));
            snprintf(buf, size, "%s %s, %s, %s", h->mnemonic, rd, csr, rs1);
            break;
        case FMT_CSR_I:
            csr_text((uint32_t)d->imm, csr, sizeof(csr));
            snprintf(buf, size, "%s %s, %s, %u", h->mnemonic, rd, csr, d->rs1);
            break;
        case FMT_I_SYS:
        case FMT_FENCE:
            snprintf(buf, size, "%s", h->mnemonic);
            break;
    }
}

void disasm_word(uint32_t raw, uint32_t pc, char* buf, size_t size) {
    DecodedInstr d;
    const InstructionHandler* h;
    if (decode_instruction(raw, &d, &h) != DECODE_OK) {
        snprintf(buf, size, ".word 0x%08x", raw);
        return;
    }
    disasm(h, &d, pc, buf, size);
}
