/* dup, dup2, fileno: holding back output in plain --batch */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "assembler.h"
#include "cli_display.h"
#include "cpu_state.h"
#include "isa_registry.h"
#include "machine.h"
#include "memory.h"
#include "pipeline_state.h"
#include "rv32f.h"
#include "rv32i_base.h"
#include "rv32m.h"
#include "syscalls.h"
#include "zicsr.h"

#define DEFAULT_MEM_SIZE (1u << 20) /* 1 MB */
#define DEFAULT_MAX_CYCLES 1000000ull

static void usage(const char* prog) {
    fprintf(
        stderr,
        "usage: %s <program.s> [options]\n"
        "  --batch              run to completion with no interaction, then "
        "dump state\n"
        "  --max-cycles N       stop --batch mode after N instructions "
        "(default %llu)\n"
        "  --mem-size N         memory size in bytes (default %u)\n"
        "  --single-cycle       the single-cycle model (the reference)\n"
        "  --hazard H           pipeline hazard unit: none, stall or forward\n"
        "  --predictor P        branch predictor: " BRANCH_PREDICTOR_NAMES
        "\n"
        "                       (--bp P is the same)\n"
        "  --lab N              behave as lab N's reference simulator (1-5); "
        "without it\n"
        "                       the options pick the lab (see RUNNING.md):\n"
        "                       --predictor or an FP program: lab 5 "
        "(forward, 2bit)\n"
        "                       --hazard: lab 3 (no prediction)\n"
        "                       neither: lab 2 (no hazard handling), or the "
        "single-cycle\n"
        "                       model for a program that is not hazard-free\n"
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
        "  --trace              print every cycle (batch mode)\n"
        "  --stats              print statistics (the pipeline always prints "
        "its block;\n"
        "                       --stats adds the details)\n"
        "  --diagram            print the pipeline diagram of the first 32 "
        "instructions\n"
        "  --dump-mem ADDR LEN  print a memory range after a batch run\n",
        prog, (unsigned long long)DEFAULT_MAX_CYCLES, DEFAULT_MEM_SIZE);
}

typedef struct {
    const char* program;
    bool batch;
    SimModel model;
    uint32_t mem_size;
    PipelineConfig pipeline;
    BatchOptions opts;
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

/* An unknown --hazard or --predictor name is an error with either model. */
static bool pipeline_names_ok(const PipelineConfig* cfg) {
    char msg[160];
    if (pipeline_check_config(cfg, msg, sizeof(msg))) return true;
    fprintf(stderr, "%s\n", msg);
    return false;
}

static bool parse_args(int argc, char** argv, Options* o) {
    memset(o, 0, sizeof(*o));
    o->model = MODEL_PIPELINE; /* --single-cycle is the oracle */
    o->mem_size = DEFAULT_MEM_SIZE;
    o->opts.max_cycles = DEFAULT_MAX_CYCLES;
    pipeline_default_config(&o->pipeline);

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v;
        if (strcmp(a, "--batch") == 0) {
            o->batch = true;
        } else if (strcmp(a, "--trace") == 0) {
            o->opts.trace = true;
        } else if (strcmp(a, "--stats") == 0) {
            o->opts.stats = true;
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
            o->opts.max_cycles = strtoull(v, NULL, 0);
        } else if ((v = option_value(argc, argv, &i, "--mem-size"))) {
            o->mem_size = (uint32_t)strtoul(v, NULL, 0);
        } else if ((v = option_value(argc, argv, &i, "--model"))) {
            o->model_set = true;
            if (strcmp(v, "single") == 0 || strcmp(v, "single-cycle") == 0) {
                o->model = MODEL_SINGLE_CYCLE;
            } else if (strcmp(v, "pipeline") == 0) {
                o->model = MODEL_PIPELINE;
            } else {
                fprintf(stderr, "unknown model '%s'\n", v);
                return false;
            }
        } else if ((v = option_value(argc, argv, &i, "--lab"))) {
            o->lab = (int)strtol(v, NULL, 10);
            if (o->lab < 1 || o->lab > 5) {
                fprintf(stderr, "bad --lab '%s' (1 to 5)\n", v);
                return false;
            }
        } else if ((v = option_value(argc, argv, &i, "--hazard"))) {
            o->pipeline.hazard = v;
            o->hazard_set = true;
            if (!pipeline_names_ok(&o->pipeline)) return false;
        } else if ((v = option_value(argc, argv, &i, "--predictor")) ||
                   (v = option_value(argc, argv, &i, "--bp"))) {
            o->pipeline.predictor = v;
            o->predictor_set = true;
            if (!pipeline_names_ok(&o->pipeline)) return false;
        } else if ((v = option_value(argc, argv, &i, "--mispredict-penalty"))) {
            if (strcmp(v, "1") != 0 && strcmp(v, "2") != 0) {
                fprintf(stderr, "bad --mispredict-penalty '%s' (1 or 2)\n", v);
                return false;
            }
            o->pipeline.late_redirect = v[0] == '2';
            o->penalty_set = true;
        } else if ((v = option_value(argc, argv, &i, "--latency"))) {
            if (!functional_units_parse(o->pipeline.units, v)) {
                fprintf(stderr,
                        "bad --latency '%s' (e.g. div=10,mul=3; 1..%d)\n", v,
                        MAX_LATENCY);
                return false;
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
            fprintf(stderr, "unrecognized option '%s'\n", a);
            return false;
        }
    }
    o->pipeline.stats_details = o->opts.stats;
    if (o->lab_hazard) { /* options given explicitly still win */
        if (!o->hazard_set) o->pipeline.hazard = o->lab_hazard;
        if (!o->predictor_set) o->pipeline.predictor = "static-nt";
        if (!o->penalty_set) o->pipeline.late_redirect = false;
        o->pipeline.lab_sheets_2_3 = true;
        o->pipeline.stats_details = true;
    }
    return o->program != NULL;
}

/*
 * One simulator, five labs. The reference implementation is a different
 * program in each lab, and the same command line means different things in
 * them: plain --batch runs the single-cycle model in lab 1 and a pipeline
 * with no hazard handling in lab 2; --hazard X runs a pipeline without
 * prediction in lab 3 and with the 2-bit predictor in lab 5. The options
 * (and whether the program uses floating point, which only lab 5 can run)
 * pick the lab, unless --lab N says it. Options given explicitly still win.
 * Returns the lab, or 0 when the options select nothing lab-specific.
 */
static int pick_lab(const Options* o, bool uses_fp) {
    if (o->lab) return o->lab;
    if (o->lab_hazard || (o->model_set && o->model == MODEL_SINGLE_CYCLE)) {
        return 0;
    }
    if (o->predictor_set || uses_fp) return 5;
    if (o->hazard_set) return 3;
    if (o->batch && !o->model_set) return 2;
    return 5; /* the debugger, or --model pipeline: the finished pipeline */
}

static void apply_lab(Options* o, int lab) {
    PipelineConfig* c = &o->pipeline;
    if (lab == 0) return;
    if (!o->model_set)
        o->model = lab == 1 ? MODEL_SINGLE_CYCLE : MODEL_PIPELINE;
    if (!o->hazard_set) c->hazard = lab == 2 ? "none" : "forward";
    if (!o->predictor_set && lab <= 3) c->predictor = "static-nt";
    c->stats_style = lab == 2 ? STATS_LAB2 : lab == 3 ? STATS_LAB3 : STATS_FULL;
}

/* Where stdout and stderr go while a run's output is held back */
typedef struct {
    int saved[2];
    FILE* held[2];
} HeldOutput;

static bool hold_output(HeldOutput* h) {
    fflush(stdout);
    fflush(stderr);
    for (int i = 0; i < 2; i++) {
        int fd = i == 0 ? STDOUT_FILENO : STDERR_FILENO;
        h->held[i] = tmpfile();
        h->saved[i] = dup(fd);
        if (!h->held[i] || h->saved[i] < 0 ||
            dup2(fileno(h->held[i]), fd) < 0) {
            return false;
        }
    }
    return true;
}

/* Puts stdout and stderr back; `show` copies what was held to them. */
static void release_output(HeldOutput* h, bool show) {
    fflush(stdout);
    fflush(stderr);
    for (int i = 0; i < 2; i++) {
        int fd = i == 0 ? STDOUT_FILENO : STDERR_FILENO;
        if (h->saved[i] >= 0) {
            dup2(h->saved[i], fd);
            close(h->saved[i]);
        }
        if (!h->held[i]) continue;
        if (show) {
            rewind(h->held[i]);
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), h->held[i])) > 0) {
                fwrite(buf, 1, n, i == 0 ? stdout : stderr);
            }
        }
        fclose(h->held[i]);
    }
    fflush(stdout);
}

/* A copy of memory, to run a program a second time from the start */
typedef struct {
    uint8_t *data, *stack;
    uint32_t heap_break;
} MemorySnapshot;

static bool snapshot_memory(const Memory* mem, MemorySnapshot* s) {
    s->data = malloc(mem->size);
    s->stack = mem->stack_size ? malloc(mem->stack_size) : NULL;
    if (!s->data || (mem->stack_size && !s->stack)) return false;
    memcpy(s->data, mem->data, mem->size);
    if (s->stack) memcpy(s->stack, mem->stack, mem->stack_size);
    s->heap_break = mem->heap_break;
    return true;
}

static void restore_memory(Memory* mem, const MemorySnapshot* s) {
    memcpy(mem->data, s->data, mem->size);
    if (s->stack) memcpy(mem->stack, s->stack, mem->stack_size);
    mem->heap_break = s->heap_break;
}

/*
 * Plain --batch is lab 2's command, but lab 1 runs the same command on the
 * single-cycle handout, and lab 1's programs are not written for a
 * pipeline without hazard handling. So the lab 2 pipeline runs first with
 * its output held back and the input it reads recorded: if no instruction
 * that committed computed with a stale operand, its result is the right
 * one and its output is shown; otherwise the program needs hazard handling
 * (it is a lab 1 program) and it runs again on the single-cycle model, from
 * the same memory image and with the same input. Nothing is read ahead
 * from stdin, so this never waits for input the program does not ask for.
 */
static void run_lab2_or_single_cycle(Machine* m, const BatchOptions* opts) {
    HeldOutput held;
    MemorySnapshot image = {0};
    CPUState start = *m->cpu;
    if (!snapshot_memory(m->mem, &image) || !hold_output(&held)) {
        free(image.data);
        free(image.stack);
        run_batch(m, opts); /* cannot check: trust the command line */
        return;
    }
    syscalls_record_input();
    m->pipeline->stop_on_stale = true;
    batch_run(m, opts);
    bool hazard_free = !m->pipeline->hazard_seen;
    release_output(&held, hazard_free);
    if (hazard_free) {
        batch_report(m, opts);
    } else {
        restore_memory(m->mem, &image);
        *m->cpu = start;
        pipeline_destroy(m->pipeline);
        m->pipeline = NULL;
        m->model = MODEL_SINGLE_CYCLE;
        syscalls_replay_input();
        run_batch(m, opts);
    }
    free(image.data);
    free(image.stack);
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

    /* 3. Pick the lab, reset the CPU at the program's entry point and run
     *    the program. */
    int lab = pick_lab(&o, program.uses_fp);
    apply_lab(&o, lab);
    CPUState cpu;
    cpu_reset(&cpu, program.entry_point);

    Machine m = {o.model, &cpu, &mem, NULL};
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
    if (o.batch && lab == 2 && !o.lab) {
        run_lab2_or_single_cycle(&m, &o.opts);
    } else if (o.batch) {
        run_batch(&m, &o.opts);
    } else {
        run_repl(&m);
    }

    pipeline_destroy(m.pipeline);
    memory_free(&mem);
    free(o.opts.dumps);
    return 0;
}
