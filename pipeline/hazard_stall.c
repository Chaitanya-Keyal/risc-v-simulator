#include "hazard.h"

/*
 * Naive interlock, no forwarding: the instruction in ID may only read the
 * register file once every older producer of its sources has written back.
 * (WB writes before ID reads in the same cycle.)
 */

/* Does the instruction with control signals `c` read register `reg`? */
static int reads(const Control *c, int reg) {
    return reg != REG_NONE && (c->src1 == reg || c->src2 == reg || c->src3 == reg);
}

/* Does the instruction in `producer` write a register that `c` reads? */
static int depends_on(const Control *c, const HazardSlot *producer) {
    return producer->valid && reads(c, producer->ctrl.dst);
}

static void decide_stall(const HazardInput *in, HazardDecision *out) {
    if (!in->id.valid) return;
    /* A producer in EX or MEM has not reached the register file yet. One in
     * WB has: it writes in the first half of this cycle. */
    if (depends_on(&in->id.ctrl, &in->ex) || depends_on(&in->id.ctrl, &in->mem)) {
        out->stall = 1;
    }
}

const HazardDetector hazard_stall = {
    "stall",
    "stall in ID until producers write back; no forwarding",
    decide_stall,
};
