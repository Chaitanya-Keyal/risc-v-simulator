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

/* Lab sheet 4 calls the units "stall" and "forward"; "naive" and
 * "forwarding" are their older names. */
const HazardDetector* hazard_detector_find(const char* name) {
    if (strcmp(name, "none") == 0) return &hazard_none;
    if (strcmp(name, "stall") == 0 || strcmp(name, "naive") == 0) {
        return &hazard_naive;
    }
    if (strcmp(name, "forward") == 0 || strcmp(name, "forwarding") == 0) {
        return &hazard_forwarding;
    }
    return NULL;
}

static bool is_ecall_slot(const PipeSlot* s) {
    return slot_ok(s) && strcmp(s->h->mnemonic, "ecall") == 0;
}

/* Does `id` read a0 or fa0, the registers an ecall may write (read int,
 * read char, sbrk, read float, ...)? */
static bool reads_ecall_result(const PipeSlot* id) {
    const InstructionHandler* h = id->h;
    const RegClass cls[3] = {h->rs1_class, h->rs2_class, h->rs3_class};
    const uint32_t reg[3] = {id->d.rs1, id->d.rs2, id->d.rs3};
    for (int i = 0; i < 3; i++) {
        if ((cls[i] == REG_INT || cls[i] == REG_FP) && reg[i] == 10) {
            return true;
        }
    }
    return false;
}

/* Does the ecall in `s` write a0 or fa0? Its service is the a7 it read in
 * ID (forwarded in EX): read int, read float, sbrk, read char, read and
 * write return a value; the print services and exit do not. Under lab
 * sheets 2 and 3's rules an ecall reads nothing early, so it may. */
static bool ecall_writes_result(const Pipeline* p, const PipeSlot* s) {
    if (p->lab_sheets_2_3) return true;
    switch (s->x.src1) {
        case 5:  /* read int */
        case 6:  /* read float */
        case 9:  /* sbrk */
        case 12: /* read char */
        case 63: /* read */
        case 64: /* write */
            return true;
        default:
            return false;
    }
}

/* An older ecall that has not reached WB (its handler runs there) and
 * writes a0 or fa0 there */
static bool ecall_pending(const Pipeline* p) {
    const PipeSlot* latches[] = {&p->next.ex_mem, &p->next.mem_wb};
    for (int i = 0; i < 2; i++) {
        if (is_ecall_slot(latches[i]) && ecall_writes_result(p, latches[i])) {
            return true;
        }
    }
    for (int i = 0; i < p->nfu; i++) {
        if (is_ecall_slot(&p->fu[i]) && ecall_writes_result(p, &p->fu[i])) {
            return true;
        }
    }
    return false;
}

StallKind hazard_check_units(const Pipeline* p, const PipeSlot* id) {
    bool ok = slot_ok(id);

    /* Serialization: ecall and ebreak read and write the architectural
     * state directly when they commit (in WB). So one may start only when
     * nothing older is still in a functional unit: everything older then
     * commits before it. Younger instructions keep moving behind it, as in
     * the lab sheets (see the ecall check at the end). The CSR instructions
     * need none of this: they run in EX, in program order (lab sheet 5). */
    if (ok && isa_is_serializing(id->h) && p->nfu > 0) return STALL_SERIALIZE;

    /* Structural: EX/MEM takes one instruction per cycle, so two
     * instructions may not finish EX in the same cycle; and an unpipelined
     * unit accepts nothing new until its current instruction is done. */
    uint64_t finish = p->cycle + id->latency;
    FuncUnit unit = ok && !isa_is_serializing(id->h) ? id->h->unit : UNIT_INT;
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
    if (ok && !isa_is_serializing(id->h) && id->h->rd_class != REG_NONE) {
        for (int i = 0; i < p->nfu; i++) {
            if (slot_writes(&p->fu[i], id->h->rd_class, id->d.rd) &&
                p->fu[i].ex_done > finish) {
                return STALL_WAW;
            }
        }
    }

    /* Precise faults: a load or store finds out in MEM that its address is
     * bad, and a CSR instruction in EX that its access is illegal; then
     * nothing younger may have committed. So nothing may finish EX before
     * an older load, store or CSR instruction that is still in a unit (an
     * fpadd, mul or div faster than a --latency int=N unit would). */
    for (int i = 0; i < p->nfu; i++) {
        const PipeSlot* f = &p->fu[i];
        if (f->valid && f->h && (f->h->mem != MEM_NONE || f->h->csr) &&
            f->ex_done > finish) {
            return STALL_PRECISE;
        }
    }

    return STALL_NONE;
}

StallKind hazard_check_common(const Pipeline* p, const PipeSlot* id) {
    StallKind units = hazard_check_units(p, id);
    if (units != STALL_NONE) return units;
    /* An ecall writes its result (a0 or fa0) in WB, too late to forward:
     * an instruction that reads one of them waits until the ecall has
     * committed. A memory access needs no such care, since WB runs before
     * MEM within a cycle. */
    if (slot_ok(id) && reads_ecall_result(id) && ecall_pending(p)) {
        return STALL_RAW;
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
