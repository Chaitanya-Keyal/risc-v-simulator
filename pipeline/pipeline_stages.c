#include <stdio.h>
#include <string.h>

#include "decoder.h"
#include "exec.h"
#include "pipeline_state.h"

/* A cycle with no commit for this long means the pipeline is stuck: that
 * would be a simulator bug, so stop instead of spinning forever. */
#define WATCHDOG_CYCLES 100000

static void set_view(Pipeline* p, StageId stage, const PipeSlot* s,
                     const char* note) {
    StageView* v = &p->view[stage];
    v->valid = s && s->valid;
    v->faulted = v->valid && s->fault.status != CPU_RUNNING;
    v->seq = v->valid ? s->seq : 0;
    v->pc = v->valid ? s->pc : 0;
    v->raw = v->valid ? s->raw : 0;
    snprintf(v->note, sizeof(v->note), "%s", note ? note : "");
}

/* Squashes every instruction younger than `seq` that has not reached WB
 * (after a fault). `squashed` counts only what redirects throw away, as in
 * the reference implementation. */
static void squash_younger(Pipeline* p, uint64_t seq) {
    PipeSlot* latches[] = {&p->cur.if_id, &p->cur.id_ex, &p->cur.ex_mem};
    for (int i = 0; i < 3; i++) {
        if (latches[i]->valid && latches[i]->seq > seq) {
            latches[i]->valid = false;
            if (latches[i] != &p->cur.if_id) p->issued--; /* had left ID */
            diagram_squash(p, latches[i]->seq);
        }
    }
    int kept = 0;
    for (int i = 0; i < p->nfu; i++) {
        if (p->fu[i].seq > seq) {
            p->issued--;
            diagram_squash(p, p->fu[i].seq);
        } else {
            p->fu[kept++] = p->fu[i];
        }
    }
    p->nfu = kept;
}

/* ------------------------------------------------------------------ */
/* WB: commit                                                         */
/* ------------------------------------------------------------------ */

/* What an instruction cost and did enters the statistics when it commits
 * (see PipeSlot.stalls). */
static void count_commit(Pipeline* p, const PipeSlot* s) {
    for (int k = 0; k < NUM_STALL_KINDS; k++) {
        p->stats.stalls[k] += s->stalls[k];
    }
    if (s->h->ctrl == CTRL_BRANCH) {
        p->stats.branches++;
        p->stats.branch_mispredicts += s->mispredicted;
    } else if (s->h->ctrl != CTRL_NONE) {
        p->stats.jumps++;
        p->stats.jump_mispredicts += s->mispredicted;
    }
    if (s->h->ctrl == CTRL_JAL) p->stats.jal++;
    if (s->h->ctrl == CTRL_JALR) p->stats.jalr++;
    p->stats.redirects += s->mispredicted;
    p->stats.squashed += s->squashed;
    p->stats.fwd_ex += s->fwd_ex;
    p->stats.fwd_mem += s->fwd_mem;
}

/* fcsr changes in EX, in program order (flags accrue there, CSR
 * instructions read and write it there). When an instruction faults, those
 * younger than it that already ran EX must leave no trace: restoring the
 * fcsr the oldest of them found undoes all of them, and keeps what every
 * older instruction did. */
static void rollback_fcsr(Pipeline* p, CPUState* cpu, uint64_t seq) {
    const PipeSlot* oldest = NULL;
    const PipeSlot* candidates[MAX_FU_SLOTS + 2];
    int n = 0;
    candidates[n++] = &p->cur.ex_mem;
    if (p->draining) candidates[n++] = &p->halting;
    for (int i = 0; i < p->nfu; i++) candidates[n++] = &p->fu[i];
    for (int i = 0; i < n; i++) {
        const PipeSlot* c = candidates[i];
        if (c->valid && c->executed && c->seq > seq &&
            (!oldest || c->seq < oldest->seq)) {
            oldest = c;
        }
    }
    if (oldest) cpu->fcsr = oldest->fcsr_before;
}

static void stage_wb(Pipeline* p, CPUState* cpu, Memory* mem) {
    PipeSlot* s = &p->cur.mem_wb;
    set_view(p, ST_WB, s, NULL);
    if (!s->valid) return;
    if (s->stale) { /* it would commit (or fault) */
        p->hazard_seen = true;
        if (p->stop_on_stale) {
            /* a trial run (see main.c): the result is wrong from here on,
             * and everything that committed so far was right, so the
             * input read so far is what the correct run reads too */
            cpu->status = CPU_HALTED;
            return;
        }
    }

    if (s->fault.status != CPU_RUNNING) {
        /* The fault becomes architectural only now that the instruction is
         * known to be on the correct path. Everything younger is thrown
         * away; anything older still in a functional unit may finish. */
        if (!p->draining || s->seq < p->halting.seq) {
            rollback_fcsr(p, cpu, s->seq);
            p->draining = true;
            p->halting = *s;
            squash_younger(p, s->seq);
            p->fetch_blocked = true;
        }
        set_view(p, ST_WB, s, "fault");
        return;
    }

    count_commit(p, s);
    if (isa_is_serializing(s->h)) {
        /* ecall / ebreak: every older instruction has committed (see
         * hazard_common.c), so the handler sees exactly the state the
         * single-cycle model would show it. A younger one may be in flight
         * behind it, but none has read a0 or fa0, and none has touched
         * memory (MEM runs after WB). No handler changes the next pc, so the
         * redirect below never happens behind an ecall. */
        cpu->pc = s->pc;
        if (slot_is_ecall(s) && !p->lab_sheets_2_3) {
            /* the a7 and a0 it read in ID, forwarded in EX (or stale,
             * with no hazard unit) */
            exec_commit_ecall(cpu, mem, s->h, &s->d, s->x.src1, s->x.src2);
        } else {
            exec_commit_serializing(cpu, mem, s->h, &s->d);
        }
        if (cpu->status != CPU_RUNNING) return; /* exit, ebreak or fault */
        if (cpu->next_pc != s->predicted_next) {
            p->redirect = true;
            p->redirect_pc = cpu->next_pc;
            p->redirect_seq = 0;
        }
        cpu->pc = cpu->next_pc;
    } else {
        exec_commit(cpu, s->h, &s->d, &s->x);
        cpu->pc = s->x.taken ? s->x.target : s->pc + 4;
    }
    p->last_commit_cycle = p->cycle;
}

/* ------------------------------------------------------------------ */
/* MEM: loads and stores                                              */
/* ------------------------------------------------------------------ */

static void stage_mem(Pipeline* p, Memory* mem) {
    PipeSlot* s = &p->cur.ex_mem;
    set_view(p, ST_MEM, s, NULL);
    if (!s->valid) return;
    PipeSlot out = *s;
    if (slot_ok(&out) && out.h->mem != MEM_NONE &&
        exec_memory_access(mem, out.h, &out.x) != MEM_OK) {
        fault_memory(&out.fault, out.h->mnemonic, out.x.addr);
    }
    p->next.mem_wb = out;
}

/* ------------------------------------------------------------------ */
/* EX: functional units, forwarding, branch resolution                */
/* ------------------------------------------------------------------ */

/* An operand's value after the forwarding multiplexer. */
static uint32_t forward(Pipeline* p, PipeSlot* e, RegClass cls, uint32_t reg,
                        uint32_t from_id) {
    if (cls == REG_NONE) return from_id;
    switch (p->hazard->forward(p, e, cls, reg)) {
        case FWD_EX_MEM:
            e->fwd_ex++;
            return p->cur.ex_mem.x.result;
        case FWD_MEM_WB:
            e->fwd_mem++;
            return p->cur.mem_wb.x.result;
        case FWD_NONE:
            break;
    }
    return from_id;
}

/* Branches and jumps resolve here: compare where execution really goes with
 * where IF guessed, and on a mismatch flush the younger instructions (in ID,
 * and with a late redirect the one IF fetches this cycle) and send IF to
 * the right address (see stage_if). */
static void resolve_control(Pipeline* p, PipeSlot* e) {
    uint32_t actual = e->x.taken ? e->x.target : e->pc + 4;
    e->mispredicted = actual != e->predicted_next;
    if (e->h->ctrl == CTRL_BRANCH) {
        p->predictor->update(p->predictor, e->pc, e->x.target, e->x.taken,
                             e->prediction);
    }
    if (e->mispredicted && !p->draining) {
        p->redirect = true;
        p->redirect_pc = actual;
        p->redirect_seq = e->seq;
    }
}

/* The branch or jump (now in a unit or in EX/MEM) whose redirect squashes
 * the instructions in ID and IF, so that the squash counts when it
 * commits. */
static PipeSlot* redirecting_slot(Pipeline* p) {
    if (p->next.ex_mem.valid && p->next.ex_mem.seq == p->redirect_seq) {
        return &p->next.ex_mem;
    }
    for (int i = 0; i < p->nfu; i++) {
        if (p->fu[i].seq == p->redirect_seq) return &p->fu[i];
    }
    return NULL;
}

/* Instructions older than `seq` that have not committed yet */
static uint64_t older_in_flight(const Pipeline* p, uint64_t seq) {
    uint64_t n = 0;
    if (slot_ok(&p->next.mem_wb) && p->next.mem_wb.seq < seq) n++;
    if (slot_ok(&p->next.ex_mem) && p->next.ex_mem.seq < seq) n++;
    for (int i = 0; i < p->nfu; i++) {
        if (slot_ok(&p->fu[i]) && p->fu[i].seq < seq) n++;
    }
    return n;
}

/* With no hazard unit, does `e` compute with a stale operand: a value other
 * than the one a forwarding unit would have given it, or a0/fa0 that an
 * older ecall still in MEM may write? Then its result may differ from the
 * single-cycle model's. (A stale read of a value that has not changed, as
 * in "auipc s0, 0; addi s0, s0, 256" at address 0, does no harm.) */
static bool reads_stale_operand(const Pipeline* p, const PipeSlot* e,
                                const RegClass cls[3], const uint32_t reg[3]) {
    const uint32_t value[3] = {e->x.src1, e->x.src2, e->x.src3};
    bool ecall_in_mem =
        slot_is_ecall(&p->cur.ex_mem) && p->cur.ex_mem.seq < e->seq;
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < p->nfu; k++) { /* not computed yet */
            if (slot_writes(&p->fu[k], cls[i], reg[i])) return true;
        }
        switch (hazard_forwarding.forward(p, e, cls[i], reg[i])) {
            case FWD_EX_MEM:
                /* MEM has run this cycle: next.mem_wb holds that
                 * instruction with its final value (a load's included) */
                if (p->next.mem_wb.x.result != value[i]) return true;
                break;
            case FWD_MEM_WB:
                if (p->cur.mem_wb.x.result != value[i]) return true;
                break;
            case FWD_NONE:
                break;
        }
        if (ecall_in_mem && cls[i] != REG_NONE && reg[i] == 10) return true;
    }
    return false;
}

static void stage_ex(Pipeline* p, CPUState* cpu) {
    PipeSlot* s = &p->cur.id_ex;
    set_view(p, ST_EX, s, NULL);
    if (s->valid) {
        PipeSlot e = *s;
        if (slot_ok(&e)) {
            RegClass cls[3];
            uint32_t reg[3];
            slot_sources(p, &e, cls, reg);
            if (p->hazard == &hazard_none) {
                e.stale = reads_stale_operand(p, &e, cls, reg);
            }
            e.x.src1 = forward(p, &e, cls[0], reg[0], e.x.src1);
            e.x.src2 = forward(p, &e, cls[1], reg[1], e.x.src2);
            e.x.src3 = forward(p, &e, cls[2], reg[2], e.x.src3);
        }
        if (slot_ok(&e) && !isa_is_serializing(e.h)) {
            e.executed = true;
            e.fcsr_before = cpu->fcsr;
            /* instret, as a CSR read here sees it: everything older,
             * committed or not (the single-cycle model's count) */
            uint64_t committed = cpu->instret;
            cpu->instret += older_in_flight(p, e.seq);
            bool ok = exec_execute(cpu, e.h, &e.d, &e.x, &e.fault);
            cpu->instret = committed;
            if (ok && e.h->ctrl != CTRL_NONE) resolve_control(p, &e);
        }
        /* the result is known now, but released only after `latency`
         * cycles: that is what makes a functional unit multi-cycle */
        e.ex_done = p->cycle + e.latency - 1;
        p->fu[p->nfu++] = e;
    }
    for (int i = 0; i < p->nfu; i++) { /* everything in a unit is in EX */
        diagram_record(p, p->fu[i].seq, p->fu[i].pc, p->fu[i].raw, ST_EX);
    }

    /* The instruction finishing EX this cycle moves on to EX/MEM. ID never
     * issues two instructions that would finish in the same cycle, so there
     * is at most one. */
    int kept = 0;
    for (int i = 0; i < p->nfu; i++) {
        if (p->fu[i].ex_done <= p->cycle && !p->next.ex_mem.valid) {
            p->next.ex_mem = p->fu[i];
        } else {
            p->fu[kept++] = p->fu[i];
        }
    }
    p->nfu = kept;
}

/* ------------------------------------------------------------------ */
/* ID: decode, hazard detection, register read                        */
/* ------------------------------------------------------------------ */

/* Why ID holds `s` instead of issuing it (see pipeline_stopped), or NULL */
static const char* hold_reason(const Pipeline* p, const PipeSlot* s) {
    if (p->issued >= p->issue_limit) return "hold: limit";
    if (p->release) return NULL;
    for (int i = 0; i < p->nbreak; i++) {
        if (p->breakpoints[i] == s->pc) return "hold: breakpoint";
    }
    return NULL;
}

static void stage_id(Pipeline* p, const CPUState* cpu) {
    PipeSlot* s = &p->cur.if_id;
    set_view(p, ST_ID, s, NULL);
    if (!s->valid) return;
    if (p->redirect) { /* fetched down the wrong path */
        memset(p->pending_stalls, 0, sizeof(p->pending_stalls));
        PipeSlot* cause = redirecting_slot(p);
        if (cause) {
            cause->squashed++;
        } else {
            p->stats.squashed++; /* a redirect from WB */
        }
        diagram_squash(p, s->seq);
        set_view(p, ST_ID, s, "squashed");
        return;
    }
    const char* hold = hold_reason(p, s);
    if (hold) {
        set_view(p, ST_ID, s, hold);
        p->next.if_id = *s; /* stay in ID; IF stalls too */
        return;
    }

    PipeSlot out = *s;
    /* The dynamic rounding mode is read at issue: frm only changes in a
     * CSR instruction, which runs in EX, and an older one has always been
     * through EX by now (EX runs before ID within a cycle). */
    if (slot_ok(&out) && out.h->has_rm &&
        !exec_rounding_mode(cpu, out.h, &out.d, &out.x.rm)) {
        fault_rounding_mode(&out.fault, out.raw, out.pc);
    }
    out.latency = slot_ok(&out) && !isa_is_serializing(out.h)
                      ? p->units[out.h->unit].latency
                      : 1;

    StallKind why = p->hazard->check(p, &out);
    if (why != STALL_NONE) {
        p->pending_stalls[why]++;
        char note[24];
        snprintf(note, sizeof(note), "stall: %s", stall_kind_name(why));
        set_view(p, ST_ID, s, note);
        p->next.if_id = *s; /* stay in ID; IF stalls too */
        return;
    }
    if (slot_ok(&out) && !isa_is_serializing(out.h)) {
        exec_read_operands(cpu, out.h, &out.d, &out.x);
    } else if (slot_is_ecall(&out) && !p->lab_sheets_2_3) {
        out.x.src1 = cpu_read_reg(cpu, 17); /* a7 */
        out.x.src2 = cpu_read_reg(cpu, 10); /* a0 */
    }
    memcpy(out.stalls, p->pending_stalls, sizeof(out.stalls));
    memset(p->pending_stalls, 0, sizeof(p->pending_stalls));
    p->next.id_ex = out;
    p->issued++;
    p->release = false;
}

/* ------------------------------------------------------------------ */
/* IF: fetch and predict                                              */
/* ------------------------------------------------------------------ */

/* Where to fetch after `s`. With a predictor, targets of branches and jal
 * come straight from the instruction bits (a branch target buffer that
 * always hits); only jalr's target (a register) is unknown here. static-nt
 * has no such hardware: fetch just goes on at pc + 4, and EX redirects it
 * for every taken branch and every jump. */
static uint32_t predict_next(Pipeline* p, PipeSlot* s) {
    uint32_t target = s->pc + (uint32_t)s->d.imm;
    switch (s->h->ctrl) {
        case CTRL_JAL: /* the target is known at fetch only with a BTB */
            return p->predictor->sequential ? s->pc + 4 : target;
        case CTRL_BRANCH:
            s->prediction = p->predictor->predict(p->predictor, s->pc, target);
            return s->prediction.taken ? target : s->pc + 4;
        default:
            return s->pc + 4;
    }
}

static void stage_if(Pipeline* p, const Memory* mem) {
    /* EX found the real next pc this cycle. With a same-cycle redirect (lab
     * sheets 2 and 3) IF fetches from there at once, so a mispredict costs
     * only the instruction squashed in ID. With a late one (lab sheet 4,
     * the default) the new pc reaches IF at the clock edge: what IF fetches
     * now is on the wrong path too, and a mispredict costs 2 cycles. A
     * redirect from WB (redirect_seq 0) is always taken at once. */
    bool late = p->redirect && p->late_redirect && p->redirect_seq != 0;
    if (p->redirect && !late) {
        p->fetch_pc = p->redirect_pc;
        p->fetch_blocked = false;
    }
    if (p->fetch_blocked) {
        set_view(p, ST_IF, NULL, NULL);
        if (late) {
            p->fetch_pc = p->redirect_pc;
            p->fetch_blocked = false;
        }
        return;
    }
    if (p->next.if_id.valid) {
        /* ID is stalled, so IF is frozen on the next instruction: it will
         * fetch it again once ID moves on */
        PipeSlot frozen;
        memset(&frozen, 0, sizeof(frozen));
        frozen.valid =
            memory_read_word(mem, p->fetch_pc, &frozen.raw) == MEM_OK;
        frozen.pc = p->fetch_pc;
        set_view(p, ST_IF, &frozen, "stall");
        return;
    }

    PipeSlot s;
    memset(&s, 0, sizeof(s));
    s.valid = true;
    s.seq = p->next_seq++;
    s.pc = p->fetch_pc;
    s.predicted_next = s.pc + 4;
    if (memory_read_word(mem, s.pc, &s.raw) != MEM_OK) {
        fault_fetch(&s.fault, s.pc);
        p->fetch_blocked = true; /* nothing to fetch until a redirect */
    } else if (decode_instruction(s.raw, &s.d, &s.h) != DECODE_OK) {
        fault_illegal(&s.fault, s.raw, s.pc);
    } else {
        s.x = exec_begin(&s.d, s.pc, RM_RNE);
        s.predicted_next = predict_next(p, &s);
    }

    if (late) { /* squashed at the clock edge, before it reaches ID */
        PipeSlot* cause = redirecting_slot(p);
        if (cause) cause->squashed++;
        diagram_squash(p, s.seq);
        set_view(p, ST_IF, &s, "squashed");
        p->fetch_pc = p->redirect_pc;
        p->fetch_blocked = false;
        return;
    }
    p->fetch_pc = s.predicted_next;
    p->next.if_id = s;
    set_view(p, ST_IF, &s, p->redirect ? "redirect" : NULL);
}

/* ------------------------------------------------------------------ */
/* One clock cycle                                                    */
/* ------------------------------------------------------------------ */

/* The stages (other than EX, recorded in stage_ex) held these this cycle */
static void record_views(Pipeline* p) {
    if (!p->diagram) return;
    const StageId stages[] = {ST_IF, ST_ID, ST_MEM, ST_WB};
    for (int i = 0; i < 4; i++) {
        const StageView* v = &p->view[stages[i]];
        if (v->valid && v->seq) {
            diagram_record(p, v->seq, v->pc, v->raw, stages[i]);
        }
    }
}

static bool pipeline_empty(const Pipeline* p) {
    return !p->next.if_id.valid && !p->next.id_ex.valid &&
           !p->next.ex_mem.valid && !p->next.mem_wb.valid && p->nfu == 0;
}

/* True while an instruction that has left ID has not committed */
static bool in_flight(const Pipeline* p) {
    return p->draining || p->cur.id_ex.valid || p->cur.ex_mem.valid ||
           p->cur.mem_wb.valid || p->nfu > 0;
}

bool pipeline_stopped(const Pipeline* p) {
    if (in_flight(p)) return false;
    if (p->issued >= p->issue_limit) return true; /* even if IF/ID is empty */
    return p->cur.if_id.valid && hold_reason(p, &p->cur.if_id) != NULL;
}

void pipeline_set_breakpoints(Pipeline* p, const uint32_t* pcs, int n) {
    p->breakpoints = pcs;
    p->nbreak = n;
    /* Only the oldest instruction that has not committed passes. If it has
     * issued already (after a 'step'), it completes anyway, and every
     * instruction still to issue is younger. */
    p->release = !in_flight(p);
}

CPUStatus pipeline_cycle(Pipeline* p, CPUState* cpu, Memory* mem) {
    if (cpu->status != CPU_RUNNING) return cpu->status;
    p->cycle = cpu->cycle_count + 1;
    memset(&p->next, 0, sizeof(p->next));
    p->redirect = false;

    stage_wb(p, cpu, mem);
    if (cpu->status != CPU_RUNNING) { /* the program ended in WB */
        p->cur.mem_wb.valid = false;
        for (int s = ST_IF; s < ST_WB; s++) set_view(p, (StageId)s, NULL, NULL);
        record_views(p);
        cpu->cycle_count = p->cycle;
        return cpu->status;
    }
    stage_mem(p, mem);
    stage_ex(p, cpu);
    stage_id(p, cpu);
    stage_if(p, mem);
    record_views(p);

    p->cur = p->next; /* the clock edge: every latch loads at once */
    cpu->cycle_count = p->cycle;

    if (p->draining && pipeline_empty(p)) {
        fault_apply(cpu, &p->halting.fault);
        cpu->pc = p->halting.pc;
    } else if (pipeline_stopped(p)) {
        /* the next instruction: held in ID, or not fetched yet because a
         * redirect has just emptied IF/ID */
        cpu->pc = p->cur.if_id.valid ? p->cur.if_id.pc : p->fetch_pc;
    } else if (p->cycle - p->last_commit_cycle > WATCHDOG_CYCLES) {
        cpu->status = CPU_HALTED;
        snprintf(cpu->fault_msg, sizeof(cpu->fault_msg),
                 "internal error: pipeline made no progress for %d cycles",
                 WATCHDOG_CYCLES);
    }
    return cpu->status;
}
