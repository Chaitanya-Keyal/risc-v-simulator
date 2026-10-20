#include <string.h>

#include "hazard_interface.h"
#include "pipeline_state.h"

/*
 * Timing used by every check below. ID runs after EX in the simulated
 * cycle t, so it sees where every older instruction will be at the start
 * of cycle t+1, which is when the instruction in ID would begin EX:
 *
 *   p->next.mem_wb   will be in WB  (writes the register file in t+1)
 *   p->next.ex_mem   will be in MEM (result available after EX)
 *   p->fu[i]         still inside a functional unit, finishing EX in
 *                    cycle fu[i].ex_done (>= t+1)
 *
 * An instruction with latency L issued now runs EX in cycles t+1 .. t+L.
 */

const char* stall_kind_name(StallKind kind) {
    switch (kind) {
        case STALL_RAW:
            return "raw";
        case STALL_LOAD_USE:
            return "load-use";
        case STALL_WAW:
            return "waw";
        case STALL_STRUCTURAL:
            return "structural";
        case STALL_SERIALIZE:
            return "serialize";
        case STALL_PRECISE:
            return "precise";
        default:
            return "none";
    }
}

const HazardDetector* hazard_detector_find(const char* name) {
    if (strcmp(name, hazard_naive.name) == 0) return &hazard_naive;
    if (strcmp(name, hazard_forwarding.name) == 0) return &hazard_forwarding;
    return NULL;
}

static bool is_serializing_slot(const PipeSlot* s) {
    return slot_ok(s) && isa_is_serializing(s->h);
}

StallKind hazard_check_common(const Pipeline* p, const PipeSlot* id) {
    bool ok = slot_ok(id);

    /* Serialization: ecall and CSR instructions read and write the
     * architectural state directly when they commit. So one may start only
     * when nothing older is still executing (everything older then commits
     * before it), and nothing younger may start until it has committed. */
    if (is_serializing_slot(&p->next.ex_mem) ||
        is_serializing_slot(&p->next.mem_wb)) {
        return STALL_SERIALIZE;
    }
    if (ok && isa_is_serializing(id->h) && p->nfu > 0) return STALL_SERIALIZE;

    /* Structural: EX/MEM takes one instruction per cycle, so two
     * instructions may not finish EX in the same cycle; and an unpipelined
     * unit accepts nothing new until its current instruction is done. */
    uint64_t finish = p->cycle + id->latency;
    FuncUnit unit = ok && id->h->compute ? id->h->unit : UNIT_INT;
    if (p->nfu >= MAX_FU_SLOTS - 1) return STALL_STRUCTURAL; /* all full */
    for (int i = 0; i < p->nfu; i++) {
        const PipeSlot* f = &p->fu[i];
        if (f->ex_done == finish) return STALL_STRUCTURAL;
        if (!p->units[unit].pipelined && slot_ok(f) && f->h->unit == unit) {
            return STALL_STRUCTURAL;
        }
    }

    /* WAW: a short instruction must not overtake a longer one that writes
     * the same register, or the older value would land last. */
    if (ok && id->h->compute && id->h->rd_class != REG_NONE) {
        for (int i = 0; i < p->nfu; i++) {
            if (slot_writes(&p->fu[i], id->h->rd_class, id->d.rd) &&
                p->fu[i].ex_done > finish) {
                return STALL_WAW;
            }
        }
    }

    /* Precise faults: a load or store finds out in MEM that its address is
     * bad, and then nothing younger may have committed. So nothing may
     * finish EX before an older load/store that is still in a unit (an
     * fpadd, mul or div faster than a --latency int=N unit would). */
    for (int i = 0; i < p->nfu; i++) {
        const PipeSlot* f = &p->fu[i];
        if (slot_ok(f) && f->h->mem != MEM_NONE && f->ex_done > finish) {
            return STALL_PRECISE;
        }
    }
    return STALL_NONE;
}

ProducerPlace hazard_find_producer(const Pipeline* p, const PipeSlot* id,
                                   RegClass cls, uint32_t reg,
                                   const PipeSlot** producer) {
    const PipeSlot* best = NULL;
    ProducerPlace place = PRODUCER_NONE;
    for (int i = 0; i < p->nfu; i++) {
        const PipeSlot* f = &p->fu[i];
        if (slot_writes(f, cls, reg) && f->seq < id->seq &&
            (!best || f->seq > best->seq)) {
            best = f;
            place = PRODUCER_IN_UNIT;
        }
    }
    const PipeSlot *m = &p->next.ex_mem, *w = &p->next.mem_wb;
    if (slot_writes(m, cls, reg) && m->seq < id->seq &&
        (!best || m->seq > best->seq)) {
        best = m;
        place = PRODUCER_EX_MEM;
    }
    if (slot_writes(w, cls, reg) && w->seq < id->seq &&
        (!best || w->seq > best->seq)) {
        best = w;
        place = PRODUCER_MEM_WB;
    }
    *producer = best;
    return place;
}
