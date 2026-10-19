#include "machine.h"

#include "executor.h"

CPUStatus machine_step(Machine* m) {
    if (m->model == MODEL_PIPELINE) {
        return pipeline_cycle(m->pipeline, m->cpu, m->mem);
    }
    return execute_cycle(m->cpu, m->mem);
}
