#include "cli_display.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csr.h"
#include "disasm.h"
#include "float_text.h"

/* ------------------------------------------------------------------ */
/* State display                                                      */
/* ------------------------------------------------------------------ */

static void print_x_registers(const CPUState* cpu) {
    printf(
        "---------------------------- registers "
        "----------------------------\n");
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 4; col++) {
            int idx = row + col * 8;
            printf("x%-2d/%-4s=0x%08x  ", idx, cpu_reg_abi_name(idx),
                   cpu_read_reg(cpu, idx));
        }
        printf("\n");
    }
}

void print_registers(const CPUState* cpu) {
    print_x_registers(cpu);
    printf("pc = 0x%08x\n", cpu->pc);
}

/* The f registers and fcsr in the reference implementation's format;
 * `values` adds the non-zero registers as decimal numbers (the debugger's
 * fregs command). */
static void print_f_registers(const CPUState* cpu, bool values) {
    printf(
        "------------------------- fp registers "
        "----------------------------\n");
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 4; col++) {
            int idx = row + col * 8;
            printf("f%-2d/%-4s=0x%08x  ", idx, cpu_freg_abi_name(idx),
                   cpu_read_freg(cpu, idx));
        }
        printf("\n");
    }
    /* "fcsr =0x00000001  (frm=0  flags: NX)", as the reference prints it */
    uint32_t flags = cpu->fcsr & FFLAGS_MASK;
    uint32_t frm = (cpu->fcsr >> FRM_SHIFT) & FRM_MASK;
    printf("fcsr =0x%08x  (frm=%u  flags: ", cpu->fcsr, frm);
    static const char* flag_names[5] = {"NX", "UF", "OF", "DZ", "NV"};
    bool any = false;
    for (int bit = 4; bit >= 0; bit--) {
        if (flags & (1u << bit)) {
            printf("%s%s", any ? " " : "", flag_names[bit]);
            any = true;
        }
    }
    printf("%s)\n", any ? "" : "none");
    if (!values) return;

    /* the non-zero registers once more, as numbers */
    int printed = 0;
    for (int idx = 0; idx < NUM_REGS; idx++) {
        uint32_t bits = cpu_read_freg(cpu, idx);
        if (bits == 0) continue;
        char text[48];
        float_to_text(bits, text, sizeof(text));
        printf("%s%s = %s", printed % 4 == 0 ? "" : "   ",
               cpu_freg_abi_name(idx), text);
        if (++printed % 4 == 0) printf("\n");
    }
    if (printed % 4 != 0) printf("\n");
}

void print_fp_registers(const CPUState* cpu) { print_f_registers(cpu, true); }

void print_status(const CPUState* cpu) {
    printf("status = %s   cycles = %llu\n", cpu_status_str(cpu->status),
           (unsigned long long)cpu->cycle_count);
    if (cpu->status == CPU_ILLEGAL_INSTRUCTION ||
        cpu->status == CPU_MEM_FAULT ||
        (cpu->status == CPU_HALTED && cpu->fault_msg[0])) {
        printf("  -> %s\n", cpu->fault_msg);
    }
    if (cpu->status == CPU_ECALL_EXIT && cpu->exit_code != 0) {
        printf("  -> exit code %d\n", cpu->exit_code);
    }
}

void print_memory_range(const Memory* mem, uint32_t base_addr,
                        uint32_t length) {
    printf(
        "------------------------ memory 0x%08x --------------------------\n",
        base_addr);
    for (uint32_t off = 0; off < length; off += 16) {
        printf("0x%08x: ", base_addr + off);
        for (uint32_t j = 0; j < 16 && off + j < length; j++) {
            uint8_t b;
            if (memory_read_byte(mem, base_addr + off + j, &b) == MEM_OK) {
                printf("%02x ", b);
            } else {
                printf("?? ");
            }
        }
        printf("\n");
    }
}

static void print_stats(const Machine* m) {
    if (m->model == MODEL_PIPELINE) {
        pipeline_print_stats(m->pipeline, m->cpu, stdout);
        return;
    }
    printf(
        "--------------------------- single-cycle "
        "--------------------------\n");
    /* not always 1: a faulting instruction uses a cycle but does not retire */
    const CPUState* cpu = m->cpu;
    double cpi = cpu->instret ? (double)cpu->cycle_count / cpu->instret : 0;
    printf("instructions retired = %llu   cycles = %llu   CPI = %.3f\n",
           (unsigned long long)cpu->instret,
           (unsigned long long)cpu->cycle_count, cpi);
}

/* single-cycle trace: the instruction about to execute */
static void print_next_instruction(const Machine* m) {
    uint32_t raw;
    char text[64] = "<fetch fault>";
    if (memory_read_word(m->mem, m->cpu->pc, &raw) == MEM_OK) {
        disasm_word(raw, m->cpu->pc, text, sizeof(text));
    }
    printf("[%6llu] 0x%08x  %s\n", (unsigned long long)m->cpu->cycle_count + 1,
           m->cpu->pc, text);
}

/* ------------------------------------------------------------------ */
/* Interactive mode                                                   */
/* ------------------------------------------------------------------ */

static void print_help(const Machine* m) {
    printf(
        "commands:\n"
        "  step [n]          execute n cycles (default 1)\n"
        "  run               execute until halt/fault/breakpoint\n"
        "  regs              show register file\n"
        "  fregs             show floating-point registers and fcsr\n"
        "  mem <addr> <len>  show memory (hex/decimal address, length in "
        "bytes)\n"
        "  break <addr>      set a breakpoint at address\n"
        "  clearbreak <addr> remove a breakpoint\n"
        "  status            show CPU status\n"
        "  stats             show execution statistics\n");
    if (m->model == MODEL_PIPELINE) {
        printf(
            "  pipe              show what each pipeline stage held in the "
            "last cycle\n");
    }
    printf(
        "  help              show this message\n"
        "  quit / exit       leave the debugger\n");
}

#define MAX_BREAKPOINTS 64

static bool at_breakpoint(const uint32_t* bps, int n, uint32_t pc) {
    for (int i = 0; i < n; i++) {
        if (bps[i] == pc) return true;
    }
    return false;
}

/* 'run': executes until the program ends, or returns true when the next
 * instruction is at a breakpoint. It stops before that instruction runs,
 * once everything before it has completed. The first instruction always
 * runs, so a run gets past the breakpoint it stopped at. */
static bool run_to_breakpoint(Machine* m, const uint32_t* bps, int n) {
    CPUState* cpu = m->cpu;
    if (m->model == MODEL_PIPELINE) {
        /* instructions complete out of order, so ID holds the one at a
         * breakpoint until everything older has committed */
        pipeline_set_breakpoints(m->pipeline, bps, n);
        while (cpu->status == CPU_RUNNING && !pipeline_stopped(m->pipeline)) {
            machine_step(m);
        }
        pipeline_set_breakpoints(m->pipeline, NULL, 0);
        return cpu->status == CPU_RUNNING;
    }
    while (cpu->status == CPU_RUNNING) {
        uint64_t retired = cpu->instret;
        machine_step(m);
        if (cpu->status == CPU_RUNNING && cpu->instret != retired &&
            at_breakpoint(bps, n, cpu->pc)) {
            return true;
        }
    }
    return false;
}

void run_repl(Machine* m) {
    CPUState* cpu = m->cpu;
    uint32_t breakpoints[MAX_BREAKPOINTS];
    int nbreak = 0;
    char line[256];

    if (m->model == MODEL_PIPELINE) {
        printf(
            "RISC-V 5-stage pipeline simulator (hazard unit: %s, branch "
            "predictor: %s) -- interactive mode ('help' for commands)\n",
            m->pipeline->hazard->name, m->pipeline->predictor->name);
    } else {
        printf(
            "RISC-V single-cycle simulator -- interactive mode ('help' for "
            "commands)\n");
    }
    print_status(cpu);

    while (1) {
        printf("(sim) ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            break;
        }

        char cmd[32] = {0}, arg1[64] = {0}, arg2[64] = {0};
        int nargs = sscanf(line, "%31s %63s %63s", cmd, arg1, arg2);
        if (nargs <= 0) continue;

        if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
            break;
        } else if (strcmp(cmd, "help") == 0) {
            print_help(m);
        } else if (strcmp(cmd, "regs") == 0) {
            print_registers(cpu);
        } else if (strcmp(cmd, "fregs") == 0) {
            print_fp_registers(cpu);
        } else if (strcmp(cmd, "status") == 0) {
            print_status(cpu);
        } else if (strcmp(cmd, "stats") == 0) {
            print_stats(m);
        } else if (strcmp(cmd, "pipe") == 0 && m->model == MODEL_PIPELINE) {
            pipeline_print_state(m->pipeline, stdout);
        } else if (strcmp(cmd, "mem") == 0) {
            if (nargs < 3) {
                printf("usage: mem <addr> <len>\n");
                continue;
            }
            uint32_t addr = (uint32_t)strtoul(arg1, NULL, 0);
            uint32_t len = (uint32_t)strtoul(arg2, NULL, 0);
            print_memory_range(m->mem, addr, len);
        } else if (strcmp(cmd, "break") == 0) {
            if (nargs < 2) {
                printf("usage: break <addr>\n");
                continue;
            }
            if (nbreak >= MAX_BREAKPOINTS) {
                printf("too many breakpoints\n");
                continue;
            }
            breakpoints[nbreak++] = (uint32_t)strtoul(arg1, NULL, 0);
            printf("breakpoint set at 0x%08x\n", breakpoints[nbreak - 1]);
        } else if (strcmp(cmd, "clearbreak") == 0) {
            if (nargs < 2) {
                printf("usage: clearbreak <addr>\n");
                continue;
            }
            uint32_t addr = (uint32_t)strtoul(arg1, NULL, 0);
            int found = 0;
            for (int i = 0; i < nbreak; i++) {
                if (breakpoints[i] == addr) {
                    breakpoints[i] = breakpoints[--nbreak];
                    found = 1;
                    break;
                }
            }
            printf(found ? "breakpoint at 0x%08x removed\n"
                         : "no breakpoint at 0x%08x\n",
                   addr);
        } else if (strcmp(cmd, "step") == 0) {
            long n = (nargs >= 2) ? strtol(arg1, NULL, 0) : 1;
            for (long i = 0; i < n; i++) {
                if (cpu->status != CPU_RUNNING) {
                    printf("machine is not running (%s)\n",
                           cpu_status_str(cpu->status));
                    break;
                }
                machine_step(m);
            }
            print_status(cpu);
            if (n == 1 && m->model == MODEL_PIPELINE) {
                pipeline_print_state(m->pipeline, stdout);
            }
        } else if (strcmp(cmd, "run") == 0) {
            if (run_to_breakpoint(m, breakpoints, nbreak)) {
                printf("hit breakpoint at 0x%08x\n", cpu->pc);
            }
            print_status(cpu);
        } else {
            printf("unknown command '%s' (try 'help')\n", cmd);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Batch mode                                                         */
/* ------------------------------------------------------------------ */

/* --max-cycles N gives a program N instructions in either model: N cycles
 * of the single-cycle model, while the pipeline issues N and stops once
 * they have committed, in the same state. */
static bool limit_reached(const Machine* m, const BatchOptions* opts) {
    if (m->model == MODEL_PIPELINE) return pipeline_stopped(m->pipeline);
    return m->cpu->cycle_count >= opts->max_cycles;
}

static void run_to_end(Machine* m, const BatchOptions* opts, bool trace) {
    if (m->model == MODEL_PIPELINE) m->pipeline->issue_limit = opts->max_cycles;
    while (m->cpu->status == CPU_RUNNING && !limit_reached(m, opts)) {
        if (trace && m->model == MODEL_SINGLE_CYCLE) print_next_instruction(m);
        machine_step(m);
        if (trace && m->model == MODEL_PIPELINE) {
            pipeline_print_trace_line(m->pipeline, stdout);
        }
    }
}

void batch_run(Machine* m, const BatchOptions* opts) {
    run_to_end(m, opts, opts->trace);
}

void run_batch(Machine* m, const BatchOptions* opts) {
    batch_run(m, opts);
    batch_report(m, opts);
}

void batch_report(Machine* m, const BatchOptions* opts) {
    CPUState* cpu = m->cpu;
    /* the reference's dump: x registers, f registers if the program used
     * floating point, then pc and status */
    printf("\n");
    print_x_registers(cpu);
    if (cpu->fp_used) print_f_registers(cpu, false);
    printf("pc = 0x%08x\n", cpu->pc);
    print_status(cpu);
    if (cpu->status == CPU_RUNNING) {
        printf("  -> stopped: reached max cycle limit (%llu)\n",
               (unsigned long long)opts->max_cycles);
    }
    if (m->model == MODEL_PIPELINE || opts->stats) print_stats(m);
    if (opts->diagram && m->model == MODEL_PIPELINE) {
        pipeline_print_diagram(m->pipeline, stdout);
    }
    for (int i = 0; i < opts->n_dumps; i++) {
        print_memory_range(m->mem, opts->dumps[i].addr, opts->dumps[i].len);
    }
}
