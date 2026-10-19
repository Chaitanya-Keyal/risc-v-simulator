#include "hazard_interface.h"
#include "pipeline_state.h"

/*
 * The always-stall hazard unit: no forwarding paths exist, so the only way
 * to get a value is to read it from the register file in ID. An instruction
 * therefore waits in ID until every older instruction that writes one of its
 * source registers has gone through WB. (WB writes in the first half of the
 * cycle and ID reads in the second, so it may issue in the producer's WB
 * cycle.) A dependent ALU instruction right behind its producer waits two
 * cycles.
 */

static StallKind naive_check(const Pipeline* p, const PipeSlot* id) {
    StallKind common = hazard_check_common(p, id);
    if (common != STALL_NONE) return common;
    if (!slot_ok(id) || !id->h->compute) return STALL_NONE;

    const InstructionHandler* h = id->h;
    const RegClass cls[3] = {h->rs1_class, h->rs2_class, h->rs3_class};
    const uint32_t reg[3] = {id->d.rs1, id->d.rs2, id->d.rs3};
    for (int i = 0; i < 3; i++) {
        const PipeSlot* producer;
        if (hazard_find_producer(p, id, cls[i], reg[i], &producer) !=
            PRODUCER_NONE) {
            return STALL_RAW; /* not in the register file yet */
        }
    }
    return STALL_NONE;
}

static ForwardSource naive_forward(const Pipeline* p, const PipeSlot* ex,
                                   RegClass cls, uint32_t reg) {
    (void)p, (void)ex, (void)cls, (void)reg;
    return FWD_NONE; /* operands always come from the register file */
}

const HazardDetector hazard_naive = {"naive", naive_check, naive_forward};
