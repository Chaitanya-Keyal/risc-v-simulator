#include "hazard_interface.h"
#include "pipeline_state.h"

/*
 * The always-stall hazard unit: no forwarding paths exist, so the only way
 * to get a value is to read it from the register file in ID. An instruction
 * therefore waits in ID while any older instruction that writes one of its
 * source registers is in EX, MEM or WB -- the lab sheet's "naive 3-latch
 * stalling", which checks the ID/EX, EX/MEM and MEM/WB latches. A dependent
 * ALU instruction right behind its producer waits three cycles. (With a
 * register file written in the first half of a cycle and read in the
 * second, as Patterson & Hennessy draw it, the WB cycle would not count and
 * it would wait two.)
 */

static StallKind naive_check(const Pipeline* p, const PipeSlot* id) {
    StallKind common = hazard_check_common(p, id);
    if (common != STALL_NONE) return common;
    if (!slot_ok(id) || isa_is_serializing(id->h)) return STALL_NONE;

    const InstructionHandler* h = id->h;
    const RegClass cls[3] = {h->rs1_class, h->rs2_class, h->rs3_class};
    const uint32_t reg[3] = {id->d.rs1, id->d.rs2, id->d.rs3};
    for (int i = 0; i < 3; i++) {
        const PipeSlot* producer;
        if (hazard_find_producer(p, id, cls[i], reg[i], &producer) !=
            PRODUCER_NONE) {
            return STALL_RAW; /* in EX or MEM */
        }
        const PipeSlot* wb = &p->cur.mem_wb; /* in WB this cycle */
        if (slot_writes(wb, cls[i], reg[i]) && wb->seq < id->seq) {
            return STALL_RAW;
        }
    }
    return STALL_NONE;
}

static ForwardSource naive_forward(const Pipeline* p, const PipeSlot* ex,
                                   RegClass cls, uint32_t reg) {
    (void)p, (void)ex, (void)cls, (void)reg;
    return FWD_NONE; /* operands always come from the register file */
}

const HazardDetector hazard_naive = {"stall", naive_check, naive_forward};
