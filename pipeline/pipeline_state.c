#include "pipeline_state.h"

#include <stdlib.h>
#include <string.h>

#include "decoder.h"
#include "disasm.h"

void pipeline_default_config(PipelineConfig* cfg) {
    /* the lab sheet's pipeline: no forwarding, no prediction */
    cfg->hazard = "naive";
    cfg->predictor = "static-nt";
    functional_units_default(cfg->units);
}

bool pipeline_check_config(const PipelineConfig* cfg, char* err,
                           size_t err_size) {
    if (!hazard_detector_find(cfg->hazard)) {
        snprintf(err, err_size,
                 "unknown hazard unit '%s' (choose naive or forwarding)",
                 cfg->hazard);
        return false;
    }
    if (!branch_predictor_exists(cfg->predictor)) {
        snprintf(err, err_size,
                 "unknown branch predictor '%s' (choose " BRANCH_PREDICTOR_NAMES
                 ")",
                 cfg->predictor);
        return false;
    }
    return true;
}

Pipeline* pipeline_create(const PipelineConfig* cfg, uint32_t entry_pc,
                          char* err, size_t err_size) {
    if (!pipeline_check_config(cfg, err, err_size)) return NULL;
    BranchPredictor* predictor = branch_predictor_create(cfg->predictor);
    Pipeline* p = calloc(1, sizeof(*p));
    if (!predictor || !p) {
        if (predictor) predictor->destroy(predictor);
        free(p);
        snprintf(err, err_size, "out of memory");
        return NULL;
    }
    p->hazard = hazard_detector_find(cfg->hazard);
    p->predictor = predictor;
    memcpy(p->units, cfg->units, sizeof(p->units));
    p->fetch_pc = entry_pc;
    p->next_seq = 1; /* seq 0 means "no instruction" in stage views */
    p->issue_limit = UINT64_MAX;
    return p;
}

void pipeline_destroy(Pipeline* p) {
    if (!p) return;
    p->predictor->destroy(p->predictor);
    free(p->diagram);
    free(p);
}

bool slot_writes(const PipeSlot* s, RegClass cls, uint32_t reg) {
    if (!slot_ok(s) || isa_is_serializing(s->h)) return false;
    if (cls == REG_NONE || s->h->rd_class != cls || s->d.rd != reg) {
        return false;
    }
    return !(cls == REG_INT && reg == 0);
}

/* ------------------------------------------------------------------ */
/* Printing                                                           */
/* ------------------------------------------------------------------ */

static const char* stage_names[NUM_STAGES] = {"IF", "ID", "EX", "MEM", "WB"};

static void describe(const StageView* v, char* buf, size_t size) {
    if (!v->valid) {
        snprintf(buf, size, "-");
    } else if (v->faulted && v->raw == 0 && v->note[0] == '\0') {
        snprintf(buf, size, "0x%08x  (fault)", v->pc);
    } else {
        char text[64];
        disasm_word(v->raw, v->pc, text, sizeof(text));
        snprintf(buf, size, "0x%08x  %s%s", v->pc, text,
                 v->faulted ? "  (fault)" : "");
    }
}

void pipeline_print_state(const Pipeline* p, FILE* out) {
    fprintf(out, "pipeline after cycle %llu (stage: instruction it held)\n",
            (unsigned long long)p->cycle);
    for (int s = 0; s < NUM_STAGES; s++) {
        char text[96];
        describe(&p->view[s], text, sizeof(text));
        if (p->view[s].note[0]) {
            fprintf(out, "  %-3s  %-44s %s\n", stage_names[s], text,
                    p->view[s].note);
        } else {
            fprintf(out, "  %-3s  %s\n", stage_names[s], text);
        }
    }
    for (int i = 0; i < p->nfu; i++) {
        const PipeSlot* f = &p->fu[i];
        char text[64];
        disasm_word(f->raw, f->pc, text, sizeof(text));
        fprintf(out,
                "  in %-5s unit: 0x%08x  %s  (finishes EX in cycle %llu)\n",
                p->units[f->h->unit].name, f->pc, text,
                (unsigned long long)f->ex_done);
    }
}

static const char* short_name(const StageView* v) {
    if (!v->valid) return "-";
    DecodedInstr d;
    const InstructionHandler* h;
    if (v->faulted || decode_instruction(v->raw, &d, &h) != DECODE_OK) {
        return "<fault>";
    }
    return h->mnemonic;
}

void pipeline_print_trace_line(const Pipeline* p, FILE* out) {
    fprintf(out, "[%6llu]", (unsigned long long)p->cycle);
    for (int s = 0; s < NUM_STAGES; s++) {
        const StageView* v = &p->view[s];
        char cell[48];
        if (v->valid) {
            snprintf(cell, sizeof(cell), "%04x %s", v->pc & 0xFFFF,
                     short_name(v));
        } else {
            snprintf(cell, sizeof(cell), "-");
        }
        fprintf(out, " %s %-14s", stage_names[s], cell);
        if (v->note[0]) fprintf(out, "(%s) ", v->note);
    }
    for (int i = 0; i < p->nfu; i++) {
        fprintf(out, "%s%s", i == 0 ? " units: " : ", ", p->fu[i].h->mnemonic);
    }
    fputc('\n', out);
}

void pipeline_print_stats(const Pipeline* p, const CPUState* cpu, FILE* out) {
    const PipelineStats* s = &p->stats;
    fprintf(
        out,
        "----------------------------- pipeline ----------------------------"
        "\n");
    fprintf(out, "hazard unit = %s   branch predictor = %s\n", p->hazard->name,
            p->predictor->name);
    fprintf(out, "functional units:");
    for (int u = 0; u < NUM_UNITS; u++) {
        fprintf(out, " %s %u%s%s", p->units[u].name, p->units[u].latency,
                p->units[u].pipelined ? "" : " (not pipelined)",
                u + 1 < NUM_UNITS ? "," : "\n");
    }
    double cpi = cpu->instret ? (double)cpu->cycle_count / cpu->instret : 0;
    fprintf(out, "instructions retired = %llu   cycles = %llu   CPI = %.3f\n",
            (unsigned long long)cpu->instret,
            (unsigned long long)cpu->cycle_count, cpi);
    uint64_t stalls = 0;
    for (int k = STALL_RAW; k < NUM_STALL_KINDS; k++) stalls += s->stalls[k];
    fprintf(out, "stall cycles:");
    for (int k = STALL_RAW; k < NUM_STALL_KINDS; k++) {
        fprintf(out, " %s = %llu%s", stall_kind_name((StallKind)k),
                (unsigned long long)s->stalls[k],
                k + 1 < NUM_STALL_KINDS ? "," : "\n");
    }
    double accuracy =
        s->branches ? 100.0 * (double)(s->branches - s->branch_mispredicts) /
                          (double)s->branches
                    : 100.0;
    fprintf(out, "branches = %llu   mispredicted = %llu   accuracy = %.1f%%\n",
            (unsigned long long)s->branches,
            (unsigned long long)s->branch_mispredicts, accuracy);
    fprintf(
        out, "jumps = %llu   mispredicted = %llu (%s)\n",
        (unsigned long long)s->jumps, (unsigned long long)s->jump_mispredicts,
        p->predictor->sequential ? "no BTB: every taken jump" : "jalr targets");
    fprintf(out,
            "squashed instructions = %llu   forwarded operands = %llu "
            "(EX/MEM %llu, MEM/WB %llu)\n",
            (unsigned long long)s->squashed,
            (unsigned long long)(s->fwd_ex + s->fwd_mem),
            (unsigned long long)s->fwd_ex, (unsigned long long)s->fwd_mem);
    /* The lab sheets' summary line, in their format: mode is the hazard
     * policy (lab sheet 3: "stall" for --pipeline, "forward" for
     * --pipeline-forward). For a program that ends with its exit ecall,
     * cycles = retired + stalls + flushes + 4. */
    fprintf(out,
            "pipeline: mode=%s cycles=%llu retired=%llu stalls=%llu "
            "flushes=%llu CPI=%.3f fwd_ex=%llu fwd_mem=%llu load_use=%llu\n",
            p->hazard == &hazard_forwarding ? "forward" : "stall",
            (unsigned long long)cpu->cycle_count,
            (unsigned long long)cpu->instret, (unsigned long long)stalls,
            (unsigned long long)s->flushes, cpi, (unsigned long long)s->fwd_ex,
            (unsigned long long)s->fwd_mem,
            (unsigned long long)s->stalls[STALL_LOAD_USE]);
}
