#include "decoder.h"

#include <stddef.h>

/* Reassembles the immediate of `format` from its scattered bit fields and
 * sign-extends it. */
static int32_t decode_immediate(InstrFormat format, uint32_t raw) {
    switch (format) {
        case FMT_R:
        case FMT_R2:
        case FMT_R4:
        case FMT_I_SYS:
            return 0;

        case FMT_I:
        case FMT_I_LOAD:
        case FMT_I_JALR:
        case FMT_FENCE:
            /* imm[11:0] = raw[31:20], sign-extended via arithmetic shift */
            return ((int32_t)raw) >> 20;

        case FMT_I_SHAMT:
            return (int32_t)((raw >> 20) & 0x1F);

        case FMT_CSR:
        case FMT_CSR_I:
            /* the CSR number is an unsigned 12-bit field */
            return (int32_t)((raw >> 20) & 0xFFF);

        case FMT_S: {
            int32_t imm11_5 = (int32_t)((raw >> 25) & 0x7F);
            int32_t imm4_0 = (int32_t)((raw >> 7) & 0x1F);
            int32_t v = (imm11_5 << 5) | imm4_0;
            if (v & 0x800) v |= (int32_t)0xFFFFF000; /* sign-extend 12-bit */
            return v;
        }

        case FMT_B: {
            int32_t b12 = (int32_t)((raw >> 31) & 0x1);
            int32_t b11 = (int32_t)((raw >> 7) & 0x1);
            int32_t b10_5 = (int32_t)((raw >> 25) & 0x3F);
            int32_t b4_1 = (int32_t)((raw >> 8) & 0xF);
            int32_t v = (b12 << 12) | (b11 << 11) | (b10_5 << 5) | (b4_1 << 1);
            if (v & 0x1000) v |= (int32_t)0xFFFFE000; /* sign-extend 13-bit */
            return v;
        }

        case FMT_U:
            return (int32_t)(raw & 0xFFFFF000);

        case FMT_J: {
            int32_t b20 = (int32_t)((raw >> 31) & 0x1);
            int32_t b19_12 = (int32_t)((raw >> 12) & 0xFF);
            int32_t b11 = (int32_t)((raw >> 20) & 0x1);
            int32_t b10_1 = (int32_t)((raw >> 21) & 0x3FF);
            int32_t v =
                (b20 << 20) | (b19_12 << 12) | (b11 << 11) | (b10_1 << 1);
            if (v & 0x100000) v |= (int32_t)0xFFE00000; /* sign-extend 21 */
            return v;
        }
    }
    return 0;
}

DecodeStatus decode_instruction(uint32_t raw, DecodedInstr* out,
                                const InstructionHandler** handler_out) {
    const InstructionHandler* h = isa_find_by_encoding(raw);
    if (!h) {
        *handler_out = NULL;
        return DECODE_UNKNOWN_INSTRUCTION;
    }

    /* These bit positions are fixed across all formats by RISC-V's design
     * (that's deliberate in the ISA, to simplify hardware decode). */
    out->opcode = raw & 0x7F;
    out->rd = (raw >> 7) & 0x1F;
    out->funct3 = (raw >> 12) & 0x7;
    out->rs1 = (raw >> 15) & 0x1F;
    out->rs2 = (raw >> 20) & 0x1F;
    out->rs3 = (raw >> 27) & 0x1F;
    out->funct7 = (raw >> 25) & 0x7F;
    out->imm = decode_immediate(h->format, raw);
    out->raw = raw;

    *handler_out = h;
    return DECODE_OK;
}
