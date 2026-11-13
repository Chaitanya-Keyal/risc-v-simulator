#ifndef HAZARD_INTERFACE_H
#define HAZARD_INTERFACE_H

/*
 * The HazardDetector contract. The pipeline asks its hazard detector two
 * questions every cycle:
 *
 *   check()   in ID: may the instruction being decoded issue to EX this
 *             cycle, or must it stall (and why)?
 *   forward() in EX: where should each source operand come from -- the value
 *             read from the register file in ID, or a newer result still in
 *             the EX/MEM or MEM/WB latch?
 *
 * Three detectors exist:
 *   hazard_none.c        no hazard handling at all (lab 2's pipeline): an
 *                        instruction reads whatever the register file holds,
 *                        stale or not, as the reference implementation does
 *   hazard_naive.c       no forwarding: an instruction waits in ID until
 *                        every producer of its operands has written the
 *                        register file ("stall")
 *   hazard_forwarding.c  full forwarding from EX/MEM and MEM/WB; the only
 *                        data stalls left are load-use and waiting on a
 *                        multi-cycle unit ("forward")
 *
 * All share the checks that do not depend on forwarding (structural, WAW,
 * serialization and precise-fault hazards), implemented in hazard_common.c.
 */

#include "isa_registry.h"

struct Pipeline;
struct PipeSlot;

typedef enum {
    STALL_NONE = 0,
    STALL_RAW,        /* an operand is not ready yet */
    STALL_LOAD_USE,   /* ...because it is being loaded right now */
    STALL_WAW,        /* would finish before an older write to its rd */
    STALL_STRUCTURAL, /* functional unit busy, or EX/MEM slot taken */
    STALL_SERIALIZE,  /* ecall/CSR access waiting for the pipeline to empty */
    STALL_PRECISE,    /* would overtake a load/store that may still fault */
    NUM_STALL_KINDS
} StallKind;

typedef enum { FWD_NONE = 0, FWD_EX_MEM, FWD_MEM_WB } ForwardSource;

typedef struct HazardDetector {
    const char* name;
    StallKind (*check)(const struct Pipeline* p, const struct PipeSlot* id);
    ForwardSource (*forward)(const struct Pipeline* p,
                             const struct PipeSlot* ex, RegClass cls,
                             uint32_t reg);
} HazardDetector;

extern const HazardDetector hazard_none;
extern const HazardDetector hazard_naive;
extern const HazardDetector hazard_forwarding;

/* By name ("none", "stall" or "forward", also "naive" or "forwarding");
 * NULL if unknown. */
const HazardDetector* hazard_detector_find(const char* name);

const char* stall_kind_name(StallKind kind);

/* ---- shared helpers (hazard_common.c) ---- */

/* Structural, WAW, serialization and precise-fault checks for the
 * instruction in ID: what keeps the pipeline itself working, with any
 * hazard unit. */
StallKind hazard_check_units(const struct Pipeline* p,
                             const struct PipeSlot* id);

/* hazard_check_units(), plus: an instruction that reads a0 or fa0 waits
 * for an older ecall (which may write them in WB) to commit. */
StallKind hazard_check_common(const struct Pipeline* p,
                              const struct PipeSlot* id);

/* Where the newest older instruction that writes (cls, reg) and has not
 * committed is, as seen from ID after this cycle's EX: in a functional
 * unit, in EX/MEM or in MEM/WB. PRODUCER_NONE if there is none. */
typedef enum {
    PRODUCER_NONE,
    PRODUCER_IN_UNIT,
    PRODUCER_EX_MEM,
    PRODUCER_MEM_WB
} ProducerPlace;

ProducerPlace hazard_find_producer(const struct Pipeline* p,
                                   const struct PipeSlot* id, RegClass cls,
                                   uint32_t reg,
                                   const struct PipeSlot** producer);

#endif /* HAZARD_INTERFACE_H */
