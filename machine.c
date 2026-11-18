#include "machine.h"

#include <stdio.h>

#include "executor.h"

CPUStatus machine_step(Machine* m) {
    if (m->model == MODEL_PIPELINE) {
        return pipeline_cycle(m->pipeline, m->cpu, m->mem);
    }
    return execute_cycle(m->cpu, m->mem);
}

/* ------------------------------------------------------------------ */
/* The SimEngine interface                                            */
/* ------------------------------------------------------------------ */

static void engine_step(SimEngine* e) { machine_step(e->impl); }

static int engine_stage_views(const SimEngine* e, PipelineStageView* views,
                              int max) {
    const Machine* m = e->impl;
    if (m->model == MODEL_PIPELINE) {
        return pipeline_stage_views(m->pipeline, views, max);
    }
    if (max < 1) return 0; /* one instruction at a time: just its pc */
    views[0] = (PipelineStageView){"PC", m->cpu->pc, false};
    return 1;
}

static void engine_format_stats(const SimEngine* e, char* buf, size_t size) {
    const Machine* m = e->impl;
    pipeline_format_stats(m->pipeline, m->cpu, buf, size);
}

void machine_engine(Machine* m, SimEngine* e) {
    if (m->model == MODEL_PIPELINE) {
        snprintf(m->name, sizeof(m->name),
                 "5-stage pipeline, hazard unit '%s', predictor '%s'",
                 m->pipeline->hazard->name, m->pipeline->predictor->name);
    } else {
        snprintf(m->name, sizeof(m->name), "single-cycle");
    }
    *e = (SimEngine){
        .name = m->name,
        .cpu = m->cpu,
        .mem = m->mem,
        .step = engine_step,
        .stage_views = engine_stage_views,
        /* the single-cycle model prints no statistics block */
        .format_stats = m->model == MODEL_PIPELINE ? engine_format_stats : NULL,
        .impl = m,
    };
}
