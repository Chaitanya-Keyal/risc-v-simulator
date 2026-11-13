#include "hazard_interface.h"
#include "pipeline_state.h"

/*
 * No hazard handling at all ("none"), the pipeline of lab 2 in the
 * reference implementation: nothing stalls for a data dependence and
 * nothing is forwarded, so an instruction uses whatever the register file
 * held when it was in ID -- stale if its producer had not reached WB yet.
 * Programs for this pipeline keep producers and consumers apart (three
 * instructions or more); other programs compute wrong values, exactly as
 * the reference does. Only the checks that keep the pipeline itself
 * working (multi-cycle units, precise faults) remain.
 */

static StallKind none_check(const Pipeline* p, const PipeSlot* id) {
    return hazard_check_units(p, id);
}

static ForwardSource none_forward(const Pipeline* p, const PipeSlot* ex,
                                  RegClass cls, uint32_t reg) {
    (void)p, (void)ex, (void)cls, (void)reg;
    return FWD_NONE;
}

const HazardDetector hazard_none = {"none", none_check, none_forward};
