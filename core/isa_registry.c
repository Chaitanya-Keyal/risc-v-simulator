#include "isa_registry.h"

#include <string.h>

static InstructionHandler g_registry[ISA_REGISTRY_MAX];
static int g_count = 0;

/* NOTE ON PERFORMANCE: lookups below are linear scans over a table of about
 * a hundred entries. That is plenty fast at teaching scale; a hash table
 * keyed on the opcode fields would be the next step if it ever mattered. */

void isa_registry_init(void) {
    g_count = 0;
    memset(g_registry, 0, sizeof(g_registry));
}

/* Fills in the operand classes an entry left blank, from its format. */
static void derive_operand_classes(InstructionHandler* h) {
    if (h->rd_class || h->rs1_class || h->rs2_class || h->rs3_class) return;
    switch (h->format) {
        case FMT_R:
            h->rd_class = h->rs1_class = h->rs2_class = REG_INT;
            break;
        case FMT_I:
        case FMT_I_LOAD:
        case FMT_I_JALR:
        case FMT_I_SHAMT:
        case FMT_R2:
        case FMT_CSR:
            h->rd_class = h->rs1_class = REG_INT;
            break;
        case FMT_S:
        case FMT_B:
            h->rs1_class = h->rs2_class = REG_INT;
            break;
        case FMT_U:
        case FMT_J:
        case FMT_CSR_I:
            h->rd_class = REG_INT;
            break;
        case FMT_R4:
            h->rd_class = h->rs1_class = h->rs2_class = h->rs3_class = REG_INT;
            break;
        case FMT_I_SYS:
        case FMT_FENCE:
            break;
    }
}

/* Builds the (mask, match) pair the decoder uses: an instruction word w is
 * this instruction iff (w & mask) == match. */
static void compute_mask_match(InstructionHandler* h) {
    uint32_t mask = 0x7F, match = h->opcode & 0x7F;
    if (h->funct3 != ANY && !h->has_rm) {
        mask |= 0x7u << 12;
        match |= ((uint32_t)h->funct3 & 0x7) << 12;
    }
    if (h->format == FMT_R4) {
        /* bits 31:27 are rs3; bits 26:25 select the precision (00 = single,
         * the only one implemented) */
        mask |= 0x3u << 25;
    } else if (h->funct7 != ANY) {
        mask |= 0x7Fu << 25;
        match |= ((uint32_t)h->funct7 & 0x7F) << 25;
    }
    if (h->match_rs2) {
        mask |= 0x1Fu << 20;
        match |= (h->rs2 & 0x1F) << 20;
    }
    h->mask = mask;
    h->match = match;
}

int register_instruction(InstructionHandler handler) {
    if (g_count >= ISA_REGISTRY_MAX) return -1;
    if (handler.has_rm) handler.funct3 = ANY;
    derive_operand_classes(&handler);
    compute_mask_match(&handler);
    g_registry[g_count++] = handler;
    return 0;
}

const InstructionHandler* isa_find_by_encoding(uint32_t raw) {
    for (int i = 0; i < g_count; i++) {
        const InstructionHandler* h = &g_registry[i];
        if ((raw & h->mask) == h->match) return h;
    }
    return NULL;
}

const InstructionHandler* isa_find_by_mnemonic(const char* mnemonic) {
    const InstructionHandler* found = NULL;
    for (int i = 0; i < g_count; i++) {
        if (strcmp(g_registry[i].mnemonic, mnemonic) == 0) {
            found = &g_registry[i]; /* keep scanning: last match wins */
        }
    }
    return found;
}

int isa_registry_count(void) { return g_count; }

const InstructionHandler* isa_registry_get(int index) {
    if (index < 0 || index >= g_count) return NULL;
    return &g_registry[index];
}

bool isa_uses_fp(const InstructionHandler* h) {
    return h->rd_class == REG_FP || h->rs1_class == REG_FP ||
           h->rs2_class == REG_FP || h->rs3_class == REG_FP;
}
