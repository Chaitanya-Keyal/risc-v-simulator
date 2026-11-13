#include "hazard_interface.h"
#include "pipeline_state.h"

/*
 * The always-stall hazard unit ("stall"): no forwarding paths exist, so the
 * only way to get a value is to read it from the register file in ID. An
 * instruction therefore waits in ID while any older instruction that writes
 * one of its source registers is in EX or MEM. A producer in WB does not
 * count: the register file is written in the first half of a cycle and read
 * in the second (Patterson & Hennessy), so a dependent ALU instruction
 * right behind its producer waits two cycles. That is the reference
 * implementation's timing. Lab sheets 2 and 3 describe "3-latch" stalling,
 * which also waits for WB (three cycles); --pipeline and --pipeline-forward
 * keep it (p->lab_sheets_2_3).
 */

static StallKind naive_check(const Pipeline* p, const PipeSlot* id) {
    StallKind common = hazard_check_common(p, id);
    if (common != STALL_NONE) return common;
    if (!slot_ok(id)) return STALL_NONE;

    RegClass cls[3];
    uint32_t reg[3];
    slot_sources(p, id, cls, reg);
    for (int i = 0; i < 3; i++) {
        const PipeSlot* producer;
        if (hazard_find_producer(p, id, cls[i], reg[i], &producer) !=
            PRODUCER_NONE) {
            return STALL_RAW; /* in EX or MEM */
        }
        const PipeSlot* wb = &p->cur.mem_wb; /* in WB this cycle */
        if (p->lab_sheets_2_3 && slot_writes(wb, cls[i], reg[i]) &&
            wb->seq < id->seq) {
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
