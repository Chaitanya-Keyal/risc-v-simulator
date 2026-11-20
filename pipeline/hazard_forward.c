#include "hazard.h"

/*
 * Full forwarding unit:
 *   EX/MEM -> EX   producer one instruction ahead (ALU result)
 *   MEM/WB -> EX   producer two ahead (ALU result or loaded value)
 *   (three ahead needs nothing: WB writes before ID reads)
 * plus a 1-cycle load-use stall. FP registers (unified numbers 32..63) are
 * forwarded exactly like integer ones.
 */

/* Does the instruction with control signals `c` read register `reg`? */
static int reads(const Control *c, int reg) {
    return reg != REG_NONE && (c->src1 == reg || c->src2 == reg || c->src3 == reg);
}

/* Where the EX instruction's source register `src` gets its value. The
 * instruction in MEM is the newer of the two producers, so it wins. A load
 * in MEM has only its address in EX/MEM, not its value, so there is
 * nothing to forward; that case never arises, because the load-use stall
 * below holds the consumer back until the load has reached WB. */
static ForwardSel forward_source(const HazardInput *in, int src) {
    if (src == REG_NONE) return FWD_NONE;
    if (in->mem.valid && in->mem.ctrl.dst == src) {
        return in->mem.ctrl.mem_op == MEMOP_LOAD ? FWD_NONE : FWD_EX_MEM;
    }
    if (in->wb.valid && in->wb.ctrl.dst == src) return FWD_MEM_WB;
    return FWD_NONE;
}

static void decide_forward(const HazardInput *in, HazardDecision *out) {
    if (in->ex.valid) {
        out->fwd1 = forward_source(in, in->ex.ctrl.src1);
        out->fwd2 = forward_source(in, in->ex.ctrl.src2);
        out->fwd3 = forward_source(in, in->ex.ctrl.src3);
    }

    /* Load-use: the load now in EX has its value only at the end of MEM,
     * one cycle too late for an instruction that enters EX right behind it. */
    if (in->id.valid && in->ex.valid && in->ex.ctrl.mem_op == MEMOP_LOAD &&
        reads(&in->id.ctrl, in->ex.ctrl.dst)) {
        out->stall = 1;
    }
}

const HazardDetector hazard_forward = {
    "forward",
    "EX->EX and MEM->EX forwarding, 1-cycle stall on load-use",
    decide_forward,
};
