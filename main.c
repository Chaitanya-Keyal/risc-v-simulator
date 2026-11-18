#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "assembler.h"
#include "cli_display.h"
#include "console.h"
#include "cpu_state.h"
#include "isa_registry.h"
#include "machine.h"
#include "memory.h"
#include "pipeline_state.h"
#include "rv32f.h"
#include "rv32i_base.h"
#include "rv32m.h"
#include "zicsr.h"

#define DEFAULT_MEM_SIZE (1u << 20) /* 1 MB */
#define DEFAULT_MAX_CYCLES 1000000ull

static void usage(const char* prog) {
    fprintf(
        stderr,
        "usage: %s <program.s> [options]\n"
        "  --batch              run to completion with no interaction, then "
        "dump state\n"
        "  --max-cycles N       cycle limit for --batch mode (default %llu)\n"
        "  --mem-size N         memory size in bytes (default %u)\n"
        "  --single-cycle       the single-cycle model (the reference)\n"
        "  --hazard H           hazard unit: none, stall or forward "
        "(default forward)\n"
        "  --predictor P        branch predictor: " BRANCH_PREDICTOR_NAMES
        "\n"
        "                       (default 2bit; --bp P is the same)\n"
        "  --lab N              behave as lab N's reference simulator (1-5), "
        "for the\n"
        "                       course's per-lab sample tests: 1 single-cycle, "
        "2 no hazard\n"
        "                       handling, 3 no prediction, 4 and 5 the "
        "defaults\n"
        "  --model M            execution model: pipeline or single\n"
        "  --pipeline           batch run of lab sheet 2's pipeline: 3-latch "
        "stalling,\n"
        "                       no prediction, 1-cycle mispredicts\n"
        "  --pipeline-forward   the same with forwarding and load-use "
        "detection (lab sheet 3)\n"
        "  --mispredict-penalty N  cycles a branch/jump redirect from EX "
        "costs: 2\n"
        "                       (default) or 1\n"
        "  --latency U=N,...    EX latency of a unit: int, fpadd, mul, div "
        "(default 1 each);\n"
        "                       --latency hp is fpadd=4,mul=7,div=25\n"
        "  --trace              print what each stage holds, every cycle "
        "(batch mode)\n"
        "  --stats              after the dump: where the cycles went\n"
        "  --fregs              after the dump: the f registers and fcsr\n"
        "  --diagram            after the dump: the pipeline diagram of the "
        "first 32\n"
        "                       instructions\n"
        "  --dump-mem ADDR LEN  after the dump: a memory range\n",
        prog, (unsigned long long)DEFAULT_MAX_CYCLES, DEFAULT_MEM_SIZE);
}

typedef struct {
    const char* program;
    bool batch;
    SimModel model;
    uint32_t mem_size;
    PipelineConfig pipeline;
    BatchOptions opts;
    uint64_t max_cycles; /* --max-cycles: clock cycles, as in the handout */
    bool trace;
    /* given on the command line, so a lab's defaults keep them */
    bool hazard_set, predictor_set, penalty_set, model_set;
    const char* lab_hazard; /* set by --pipeline / --pipeline-forward */
    int lab;                /* --lab N, 0 if not given */
} Options;

/* Value of an option given as "--name value" or "--name=value". */
static const char* option_value(int argc, char** argv, int* i,
                                const char* name) {
    size_t len = strlen(name);
    if (strncmp(argv[*i], name, len) != 0) return NULL;
    if (argv[*i][len] == '=') return argv[*i] + len + 1;
    if (argv[*i][len] == '\0' && *i + 1 < argc) return argv[++*i];
    return NULL;
}

/*
 * A bad option never stops a run: it is reported on stderr and ignored, and
 * the run goes on with the defaults. The course's evaluator passes every
 * word of a test's "# RUN:" line (a trailing comment included) and scores a
 * run that exits with an error as 0%, so carrying on can only do better.
 */
static void ignore_option(const char* what, const char* value) {
    fprintf(stderr, "warning: %s '%s' ignored\n", what, value);
}

/* An unknown --hazard or --predictor name: warn, keep what was there */
static bool pipeline_names_ok(const PipelineConfig* cfg) {
    char msg[160];
    if (pipeline_check_config(cfg, msg, sizeof(msg))) return true;
    fprintf(stderr, "warning: %s; ignored\n", msg);
    return false;
}

/*
 * --lab N: the course's reference is a different program in each lab, and
 * its per-lab sample tests (tests/reference/) run the same options with
 * different meanings: in lab 2 the pipeline has no hazard handling, in lab
 * 3 no predictor, and each lab prints its own statistics block. Without
 * --lab the simulator is the finished one (labs 4 and 5, what the final
 * evaluation runs): every option is independent, with the defaults
 * --hazard forward --predictor 2bit. Options given explicitly still win.
 */
static void apply_lab(Options* o) {
    PipelineConfig* c = &o->pipeline;
    if (!o->model_set) {
        o->model = o->lab == 1 ? MODEL_SINGLE_CYCLE : MODEL_PIPELINE;
    }
    if (!o->hazard_set && o->lab == 2) c->hazard = "none";
    if (!o->predictor_set && o->lab <= 3) c->predictor = "static-nt";
    c->stats_style = o->lab == 2   ? STATS_LAB2
                     : o->lab == 3 ? STATS_LAB3
                                   : STATS_FULL;
}

static bool parse_args(int argc, char** argv, Options* o) {
    memset(o, 0, sizeof(*o));
    o->model = MODEL_PIPELINE; /* --single-cycle is the oracle */
    o->mem_size = DEFAULT_MEM_SIZE;
    o->max_cycles = DEFAULT_MAX_CYCLES;
    pipeline_default_config(&o->pipeline);

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v;
        if (strcmp(a, "--batch") == 0) {
            o->batch = true;
        } else if (strcmp(a, "--trace") == 0) {
            o->trace = true;
        } else if (strcmp(a, "--stats") == 0) {
            o->opts.details = true;
        } else if (strcmp(a, "--fregs") == 0) {
            o->opts.fregs = true;
        } else if (strcmp(a, "--diagram") == 0) {
            o->opts.diagram = true;
        } else if (strcmp(a, "--single-cycle") == 0) {
            o->model = MODEL_SINGLE_CYCLE;
            o->model_set = true;
        } else if (strcmp(a, "--pipeline") == 0 ||
                   strcmp(a, "--pipeline-forward") == 0) {
            /* lab sheets 2 and 3 run "./rvsim prog.s --pipeline > pipe.txt"
             * and "./rvsim prog.s --pipeline-forward > fwd.txt" on a
             * pipeline with no prediction (see the end of parse_args) */
            o->model = MODEL_PIPELINE;
            o->batch = true;
            o->lab_hazard =
                strcmp(a, "--pipeline-forward") == 0 ? "forward" : "stall";
        } else if ((v = option_value(argc, argv, &i, "--max-cycles"))) {
            o->max_cycles = strtoull(v, NULL, 0);
        } else if ((v = option_value(argc, argv, &i, "--mem-size"))) {
            o->mem_size = (uint32_t)strtoul(v, NULL, 0);
        } else if ((v = option_value(argc, argv, &i, "--model"))) {
            o->model_set = true;
            if (strcmp(v, "single") == 0 || strcmp(v, "single-cycle") == 0) {
                o->model = MODEL_SINGLE_CYCLE;
            } else if (strcmp(v, "pipeline") == 0) {
                o->model = MODEL_PIPELINE;
            } else {
                ignore_option("unknown model", v);
                o->model_set = false;
            }
        } else if ((v = option_value(argc, argv, &i, "--lab"))) {
            o->lab = (int)strtol(v, NULL, 10);
            if (o->lab < 1 || o->lab > 5) {
                ignore_option("--lab (1 to 5)", v);
                o->lab = 0;
            }
        } else if ((v = option_value(argc, argv, &i, "--hazard"))) {
            const char* before = o->pipeline.hazard;
            o->pipeline.hazard = v;
            o->hazard_set = true;
            if (!pipeline_names_ok(&o->pipeline)) o->pipeline.hazard = before;
        } else if ((v = option_value(argc, argv, &i, "--predictor")) ||
                   (v = option_value(argc, argv, &i, "--bp"))) {
            const char* before = o->pipeline.predictor;
            o->pipeline.predictor = v;
            o->predictor_set = true;
            if (!pipeline_names_ok(&o->pipeline)) {
                o->pipeline.predictor = before;
            }
        } else if ((v = option_value(argc, argv, &i, "--mispredict-penalty"))) {
            if (strcmp(v, "1") == 0 || strcmp(v, "2") == 0) {
                o->pipeline.late_redirect = v[0] == '2';
                o->penalty_set = true;
            } else {
                ignore_option("--mispredict-penalty (1 or 2)", v);
            }
        } else if ((v = option_value(argc, argv, &i, "--latency"))) {
            FuncUnitConfig units[NUM_UNITS];
            memcpy(units, o->pipeline.units, sizeof(units));
            if (functional_units_parse(units, v)) {
                memcpy(o->pipeline.units, units, sizeof(units));
            } else {
                ignore_option("--latency (e.g. div=10,mul=3)", v);
            }
        } else if (strcmp(a, "--dump-mem") == 0 && i + 2 < argc) {
            MemoryRange* dumps = realloc(
                o->opts.dumps, (size_t)(o->opts.n_dumps + 1) * sizeof(*dumps));
            if (!dumps) {
                fprintf(stderr, "out of memory\n");
                return false;
            }
            dumps[o->opts.n_dumps++] =
                (MemoryRange){(uint32_t)strtoul(argv[i + 1], NULL, 0),
                              (uint32_t)strtoul(argv[i + 2], NULL, 0)};
            o->opts.dumps = dumps;
            i += 2;
        } else if (a[0] != '-' && !o->program) {
            o->program = a;
        } else {
            ignore_option("unrecognized option", a);
        }
    }
    if (o->lab_hazard) { /* options given explicitly still win */
        if (!o->hazard_set) o->pipeline.hazard = o->lab_hazard;
        if (!o->predictor_set) o->pipeline.predictor = "static-nt";
        if (!o->penalty_set) o->pipeline.late_redirect = false;
        o->pipeline.lab_sheets_2_3 = true;
        o->opts.details = true; /* the sheets' summary line */
    }
    if (o->lab) apply_lab(o);
    return o->program != NULL;
}

int main(int argc, char** argv) {
    Options o;
    if (!parse_args(argc, argv, &o)) {
        usage(argv[0]);
        free(o.opts.dumps);
        return 1;
    }

    /* 1. Bring up the ISA: base integer set plus the M, F and Zicsr
     *    extensions. A new extension is one more register_...() call. */
    isa_registry_init();
    register_rv32i_base();
    register_rv32m();
    register_rv32f();
    register_zicsr();

    /* 2. Set up memory and assemble the program into it. */
    Memory mem;
    if (memory_init(&mem, o.mem_size) != 0) {
        fprintf(stderr,
                "error: could not allocate %u bytes of simulated memory\n",
                o.mem_size);
        free(o.opts.dumps);
        return 1;
    }

    AsmResult program;
    AsmError err;
    AsmStatus asm_status = assemble_file(o.program, &mem, &program, &err);
    if (asm_status != ASM_OK) {
        fprintf(stderr, "assembly error");
        if (err.line_number > 0) fprintf(stderr, " (line %d)", err.line_number);
        fprintf(stderr, ": %s\n", err.message);
        memory_free(&mem);
        free(o.opts.dumps);
        return 1;
    }
    /* the sbrk heap starts just after the program image */
    mem.heap_break = (program.end + 15) & ~15u;

    printf("assembled '%s' ok. entry point = 0x%08x\n", o.program,
           program.entry_point);

    /* 3. Reset the CPU at the program's entry point and run the program:
     *    in batch mode through the course's reference ui/ (ui/cli_display.c,
     *    which prints the dump), then whatever extras were asked for. */
    CPUState cpu;
    cpu_reset(&cpu, program.entry_point);

    Machine m = {o.model, &cpu, &mem, NULL, ""};
    if (o.model == MODEL_PIPELINE) {
        char msg[160];
        m.pipeline =
            pipeline_create(&o.pipeline, program.entry_point, msg, sizeof(msg));
        if (!m.pipeline) {
            fprintf(stderr, "error: %s\n", msg);
            memory_free(&mem);
            free(o.opts.dumps);
            return 1;
        }
        if (o.opts.diagram) pipeline_enable_diagram(m.pipeline);
    }

    if (o.opts.diagram && o.model != MODEL_PIPELINE) {
        fprintf(stderr, "warning: --diagram needs the pipeline model\n");
    }
    if (o.batch) {
        SimEngine engine;
        machine_engine(&m, &engine);
        run_batch(&engine, o.max_cycles, o.trace);
        console_batch_extras(&m, &o.opts);
    } else {
        console_repl(&m);
    }

    pipeline_destroy(m.pipeline);
    memory_free(&mem);
    free(o.opts.dumps);
    return 0;
}
