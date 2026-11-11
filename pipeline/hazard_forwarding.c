#include "hazard_interface.h"
#include "pipeline_state.h"

/*
 * The forwarding unit and the hazard detection unit that goes with it.
 *
 * Forwarding (in EX): a source operand is taken from
 *   EX/MEM  if the instruction now in MEM writes that register (the newest
 *           value, so it wins), else from
 *   MEM/WB  if the instruction now in WB writes it, else
 *   the register file value read in ID.
 * In textbook form, for operand rs1 (rs2 and FP operands alike):
 *   if (EX/MEM.RegWrite && EX/MEM.rd != 0 && EX/MEM.rd == ID/EX.rs1)
 *       ForwardA = EX/MEM
 *   else if (MEM/WB.RegWrite && MEM/WB.rd != 0 && MEM/WB.rd == ID/EX.rs1)
 *       ForwardA = MEM/WB
 * with the register file (integer or FP) part of the comparison.
 *
 * Hazard detection (in ID): forwarding covers everything except
 *   - load-use: a load's value exists only after MEM, so an instruction
 *     that needs it right away waits one cycle;
 *   - multi-cycle units: a result still inside fpadd/mul/div is not in any
 *     latch yet, so the consumer waits until it reaches EX/MEM.
 */

static StallKind forwarding_check(const Pipeline* p, const PipeSlot* id) {
    StallKind common = hazard_check_common(p, id);
    if (common != STALL_NONE) return common;
    if (!slot_ok(id) || isa_is_serializing(id->h)) return STALL_NONE;

    const InstructionHandler* h = id->h;
    const RegClass cls[3] = {h->rs1_class, h->rs2_class, h->rs3_class};
    const uint32_t reg[3] = {id->d.rs1, id->d.rs2, id->d.rs3};
    for (int i = 0; i < 3; i++) {
        const PipeSlot* producer;
        switch (hazard_find_producer(p, id, cls[i], reg[i], &producer)) {
            case PRODUCER_IN_UNIT: /* still being computed */
                return STALL_RAW;
            case PRODUCER_EX_MEM: /* forwardable unless it is a load */
                if (producer->h->mem == MEM_LOAD) return STALL_LOAD_USE;
                break;
            case PRODUCER_MEM_WB: /* forwardable from MEM/WB */
            case PRODUCER_NONE:   /* register file is up to date */
                break;
        }
    }
    return STALL_NONE;
}

static ForwardSource forwarding_forward(const Pipeline* p, const PipeSlot* ex,
                                        RegClass cls, uint32_t reg) {
    const PipeSlot *mem = &p->cur.ex_mem, *wb = &p->cur.mem_wb;
    if (slot_writes(mem, cls, reg) && mem->seq < ex->seq) return FWD_EX_MEM;
    if (slot_writes(wb, cls, reg) && wb->seq < ex->seq) return FWD_MEM_WB;
    return FWD_NONE;
}

const HazardDetector hazard_forwarding = {"forward", forwarding_check,
                                          forwarding_forward};
