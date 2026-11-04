#include "pipeline_state.h"

#include <stdlib.h>
#include <string.h>

#include "decoder.h"
#include "disasm.h"

void pipeline_default_config(PipelineConfig* cfg) {
    /* lab sheet 4's pipeline: forwarding, 2-bit counters, and a mispredict
     * found in EX costs 2 cycles */
    cfg->hazard = "forward";
    cfg->predictor = "2bit";
    cfg->late_redirect = true;
    functional_units_default(cfg->units);
}

bool pipeline_check_config(const PipelineConfig* cfg, char* err,
                           size_t err_size) {
    if (!hazard_detector_find(cfg->hazard)) {
        snprintf(err, err_size,
                 "unknown hazard unit '%s' (choose stall or forward)",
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
    p->late_redirect = cfg->late_redirect;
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

/* Lab sheet 4's trace line, "[cycle 7] IF 0x00000018 | ID 0x00000014 |
 * ... | WB 0x00000008" with ---------- for a bubble, then what the stages
 * noted (stalls, squashes) and the instructions inside EX units. */
void pipeline_print_trace_line(const Pipeline* p, FILE* out) {
    fprintf(out, "[cycle %llu]", (unsigned long long)p->cycle);
    for (int s = 0; s < NUM_STAGES; s++) {
        const StageView* v = &p->view[s];
        fprintf(out, "%s %s ", s == 0 ? "" : " |", stage_names[s]);
        if (v->valid) {
            fprintf(out, "0x%08x", v->pc);
        } else {
            fprintf(out, "----------");
        }
    }
    const char* sep = "   ";
    for (int s = 0; s < NUM_STAGES; s++) {
        if (p->view[s].note[0]) {
            fprintf(out, "%s%s %s", sep, stage_names[s], p->view[s].note);
            sep = ", ";
        }
    }
    for (int i = 0; i < p->nfu; i++) {
        fprintf(out, "%s%s", i == 0 ? "   units: " : ", ",
                p->fu[i].h->mnemonic);
    }
    fputc('\n', out);
}

/* One "name = value   comment" line of the statistics block */
static void stat_line(FILE* out, const char* name, const char* value,
                      const char* comment) {
    if (comment) {
        fprintf(out, "%-16s= %-10s%s\n", name, value, comment);
    } else {
        fprintf(out, "%-16s= %s\n", name, value);
    }
}

static void stat_count(FILE* out, const char* name, uint64_t n,
                       const char* comment) {
    char value[24];
    snprintf(value, sizeof(value), "%llu", (unsigned long long)n);
    stat_line(out, name, value, comment);
}

/* The block lab sheet 4 shows at the end of a --batch run, then the
 * details behind it, then lab sheet 3's one-line summary. */
void pipeline_print_stats(const Pipeline* p, const CPUState* cpu, FILE* out) {
    const PipelineStats* s = &p->stats;
    const unsigned penalty = p->late_redirect ? 2 : 1;
    const bool no_btb = p->predictor->sequential;
    char text[160];

    snprintf(text, sizeof(text), "5-stage, hazard unit '%s', predictor '%s'",
             p->hazard->name, p->predictor->name);
    stat_line(out, "pipeline", text, NULL);
    stat_count(out, "retired", cpu->instret, NULL);
    snprintf(text, sizeof(text), "retired + 4 + %u x redirects + stalls",
             penalty);
    stat_count(out, "cycles", cpu->cycle_count, text);
    double cpi = cpu->instret ? (double)cpu->cycle_count / cpu->instret : 0;
    snprintf(text, sizeof(text), "%.3f", cpi);
    stat_line(out, "CPI", text, NULL);
    uint64_t stalls = 0;
    for (int k = STALL_RAW; k < NUM_STALL_KINDS; k++) stalls += s->stalls[k];
    stat_count(out, "stalls", stalls, NULL);
    stat_count(out, "forwards", s->fwd_ex + s->fwd_mem, NULL);
    stat_count(out, "branches", s->branches, "conditional branches executed");
    stat_count(out, "mispredicts", s->branch_mispredicts,
               "... of which the guess was wrong");
    if (s->branches) {
        snprintf(text, sizeof(text), "%.1f%%",
                 100.0 * (double)(s->branches - s->branch_mispredicts) /
                     (double)s->branches);
    } else {
        snprintf(text, sizeof(text), "n/a");
    }
    stat_line(out, "accuracy", text, NULL);
    snprintf(text, sizeof(text), "no BTB, fixed in EX: %u cycle%s each",
             penalty, penalty == 1 ? "" : "s");
    stat_count(out, "jal", s->jal, no_btb ? text : "redirected in IF: free");
    snprintf(text, sizeof(text), "never predicted: %u cycle%s each", penalty,
             penalty == 1 ? "" : "s");
    stat_count(out, "jalr", s->jalr, text);
    stat_count(out, "redirects", s->redirects,
               no_btb ? "mispredicts + jal + jalr" : "mispredicts + jalr");
    snprintf(text, sizeof(text), "instructions thrown away (%u per redirect)",
             penalty);
    stat_count(out, "squashed", s->squashed, text);

    text[0] = '\0';
    for (int k = STALL_RAW; k < NUM_STALL_KINDS; k++) {
        size_t len = strlen(text);
        snprintf(text + len, sizeof(text) - len, "%s%s %llu",
                 k == STALL_RAW ? "" : ", ", stall_kind_name((StallKind)k),
                 (unsigned long long)s->stalls[k]);
    }
    stat_line(out, "stall kinds", text, NULL);
    snprintf(text, sizeof(text), "EX/MEM %llu, MEM/WB %llu",
             (unsigned long long)s->fwd_ex, (unsigned long long)s->fwd_mem);
    stat_line(out, "forwarded from", text, NULL);
    text[0] = '\0';
    for (int u = 0; u < NUM_UNITS; u++) {
        size_t len = strlen(text);
        snprintf(text + len, sizeof(text) - len, "%s%s %u%s",
                 u == 0 ? "" : ", ", p->units[u].name, p->units[u].latency,
                 p->units[u].pipelined ? "" : " (not pipelined)");
    }
    stat_line(out, "EX units", text, NULL);

    /* Lab sheet 3's summary line: mode is the hazard unit ("stall" for
     * --pipeline, "forward" for --pipeline-forward), and flushes counts
     * the cycles lost to redirects. For a program that ends with its exit
     * ecall, cycles = retired + stalls + flushes + 4. */
    fprintf(out,
            "pipeline: mode=%s cycles=%llu retired=%llu stalls=%llu "
            "flushes=%llu CPI=%.3f fwd_ex=%llu fwd_mem=%llu load_use=%llu\n",
            p->hazard->name, (unsigned long long)cpu->cycle_count,
            (unsigned long long)cpu->instret, (unsigned long long)stalls,
            (unsigned long long)(penalty * s->redirects), cpi,
            (unsigned long long)s->fwd_ex, (unsigned long long)s->fwd_mem,
            (unsigned long long)s->stalls[STALL_LOAD_USE]);
}
