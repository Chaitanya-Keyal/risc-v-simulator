#ifndef PIPELINE_STATE_H
#define PIPELINE_STATE_H

/*
 * The classic 5-stage in-order pipeline:
 *
 *     IF -> [IF/ID] -> ID -> [ID/EX] -> EX -> [EX/MEM] -> MEM -> [MEM/WB] -> WB
 *
 * Each [latch] is a PipeSlot: the instruction travelling between two stages
 * plus everything later stages need (decoded fields, operand values,
 * results, the branch prediction, a pending fault). EX holds the
 * functional units of functional_units.h; instructions that need more than
 * one EX cycle wait inside their unit (Pipeline.fu) until they finish.
 *
 * One call to pipeline_cycle() simulates one clock cycle. The stages run in
 * reverse order (WB, MEM, EX, ID, IF): each reads the latch in front of it
 * as it was at the start of the cycle (cur) and writes the latch behind it
 * (next), which becomes cur when the cycle ends -- exactly like the
 * registers between hardware stages, which all load on the same clock edge.
 * Running WB first also models the register file being written in the
 * first half of a cycle and read in the second half, so ID sees what WB
 * writes in the same cycle.
 *
 * pipeline_stages.c has the stages; hazard_*.c decide stalls and
 * forwarding; branch_predictor_*.c predict branches.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "branch_predictor_interface.h"
#include "cpu_state.h"
#include "exec.h"
#include "functional_units.h"
#include "hazard_interface.h"
#include "isa_registry.h"
#include "memory.h"
#include "sim_engine.h"

typedef struct PipeSlot {
    bool valid;   /* false = bubble */
    uint64_t seq; /* fetch order, i.e. program order */
    uint32_t pc;
    uint32_t raw;
    DecodedInstr d;
    const InstructionHandler* h; /* NULL if the fetch or decode failed */
    uint32_t predicted_next;     /* where IF went after this instruction */
    BranchPrediction prediction; /* conditional branches only */
    Fault fault;      /* status != CPU_RUNNING: raise it when it reaches WB */
    ExecCtx x;        /* operands (from ID), results (from EX and MEM) */
    unsigned latency; /* EX cycles this instruction needs */
    uint64_t ex_done; /* cycle in which it finishes EX */
    /* What it cost, added to the statistics when it commits (so nothing
     * fetched after the exit ecall counts): the cycles it stalled in ID,
     * whether EX found its branch/jump guess wrong (one flush), how many
     * instructions that flush threw away, and how many of its operands
     * came from the EX/MEM and the MEM/WB latch. */
    uint32_t stalls[NUM_STALL_KINDS];
    bool mispredicted;
    /* fcsr is read and written in EX (lab sheet 5); a fault in an older
     * instruction restores what the oldest younger one found there */
    bool executed;
    uint32_t fcsr_before;
    uint32_t squashed;
    uint32_t fwd_ex, fwd_mem;
} PipeSlot;

typedef struct {
    PipeSlot if_id, id_ex, ex_mem, mem_wb;
} PipelineLatches;

/* What each stage held during the last simulated cycle (for traces) */
typedef enum { ST_IF, ST_ID, ST_EX, ST_MEM, ST_WB, NUM_STAGES } StageId;

typedef struct {
    bool valid;
    bool faulted; /* carries a fault (fetch/decode/memory) */
    uint64_t seq; /* 0: not a fetched instruction (a frozen fetch) */
    uint32_t pc;
    uint32_t raw;
    char note[24]; /* "stall: raw", "squashed", ... */
} StageView;

/* The classic instruction x cycle chart, recorded for --diagram
 * (pipeline_diagram.c): which stage each of the first DIAGRAM_ROWS fetched
 * instructions was in, cycle by cycle. */
#define DIAGRAM_ROWS 32
#define DIAGRAM_CYCLES 64

typedef struct {
    int rows; /* instructions recorded, in fetch order */
    uint32_t pc[DIAGRAM_ROWS], raw[DIAGRAM_ROWS];
    bool squashed[DIAGRAM_ROWS];
    uint8_t stage[DIAGRAM_ROWS][DIAGRAM_CYCLES]; /* StageId + 1, 0 = none */
} PipelineDiagram;

/* Everything is counted for committed instructions only, so for a program
 * that ends with an exit ecall
 *     cycles = retired + stalls + penalty x redirects + 4
 * (every cycle either retires an instruction, is lost to a stall or to a
 * flush, or is one of the 4 cycles it takes the first instruction to reach
 * WB), where the penalty is 2 cycles with a late redirect and 1 with a
 * same-cycle one. tests/run_tests.py checks it for every program. */
typedef struct {
    uint64_t stalls[NUM_STALL_KINDS]; /* cycles ID held an instruction */
    uint64_t redirects;               /* mispredicted branches and jumps */
    uint64_t squashed;                /* wrong-path instructions flushed */
    uint64_t branches, branch_mispredicts;
    uint64_t jumps, jump_mispredicts; /* jal + jalr */
    uint64_t jal, jalr;
    uint64_t fwd_ex, fwd_mem; /* operands taken from EX/MEM, MEM/WB */
} PipelineStats;

#define MAX_FU_SLOTS 64 /* > total latency of all units */

/* Which statistics block a run ends with: the reference implementation's,
 * lab by lab (see pipeline_print_stats) */
typedef enum {
    STATS_LAB2, /* no hazard handling: retired, CPI, redirects, squashed */
    STATS_LAB3, /* + the hazard unit, stalls and forwards */
    STATS_FULL  /* + the predictor and the branch counts (labs 4 and 5) */
} StatsStyle;

typedef struct Pipeline {
    PipelineLatches cur;       /* latch contents at the start of this cycle */
    PipelineLatches next;      /* being filled in during this cycle */
    PipeSlot fu[MAX_FU_SLOTS]; /* instructions inside EX functional units */
    int nfu;

    uint64_t cycle; /* number of the cycle being simulated (1-based) */
    uint32_t fetch_pc;
    uint64_t next_seq;
    bool fetch_blocked;    /* a fetch faulted: wait for a redirect */
    bool redirect;         /* this cycle: flush IF/ID and fetch from ... */
    uint32_t redirect_pc;  /* ... here (set by EX or WB) */
    uint64_t redirect_seq; /* the branch/jump that redirected (0: WB) */
    bool late_redirect;    /* a mispredict costs 2 cycles, not 1 */
    bool lab_sheets_2_3;   /* see PipelineConfig */

    const HazardDetector* hazard;
    BranchPredictor* predictor;
    FuncUnitConfig units[NUM_UNITS];
    PipelineStats stats;

    /* A fault reached WB: squash everything younger, let older
     * long-latency instructions finish, then stop with this fault. */
    bool draining;
    PipeSlot halting;

    /* Stopping points (see pipeline_stopped): ID holds an instruction
     * instead of issuing it once issue_limit instructions have issued, or
     * when its pc is one of the breakpoints. */
    uint64_t issue_limit; /* UINT64_MAX: no limit */
    uint64_t issued;      /* instructions that left ID and were not squashed */
    const uint32_t* breakpoints; /* see pipeline_set_breakpoints */
    int nbreak;
    bool release; /* the next instruction to issue passes the breakpoints */

    uint32_t pending_stalls[NUM_STALL_KINDS]; /* of the instruction in ID */

    StageView view[NUM_STAGES];
    uint64_t last_commit_cycle; /* for the deadlock watchdog */
    PipelineDiagram* diagram;   /* NULL unless --diagram was given */
    StatsStyle stats_style;
} Pipeline;

typedef struct {
    const char* hazard;    /* "none", "stall" or "forward" */
    const char* predictor; /* one of BRANCH_PREDICTOR_NAMES */
    bool late_redirect;    /* see stage_if in pipeline_stages.c */
    /* Lab sheets 2 and 3's timing, which the reference implementation's
     * tests do not follow: the stall unit also waits for a producer in WB,
     * and ecall reads a7 and a0 from the register file when it commits
     * instead of through the hazard unit (--pipeline, --pipeline-forward). */
    bool lab_sheets_2_3;
    StatsStyle stats_style;
    FuncUnitConfig units[NUM_UNITS];
} PipelineConfig;

void pipeline_default_config(PipelineConfig* cfg);

/* Returns false (with a message in err) if cfg names an unknown hazard unit
 * or branch predictor. */
bool pipeline_check_config(const PipelineConfig* cfg, char* err,
                           size_t err_size);

/* Returns NULL (with a message in err) if the configuration is invalid. */
Pipeline* pipeline_create(const PipelineConfig* cfg, uint32_t entry_pc,
                          char* err, size_t err_size);
void pipeline_destroy(Pipeline* p);

/* Simulates one clock cycle. */
CPUStatus pipeline_cycle(Pipeline* p, CPUState* cpu, Memory* mem);

/* Breakpoints for a debugger 'run' (NULL, 0 removes them). ID holds an
 * instruction whose pc is one of them. As in the single-cycle model, the
 * run's first instruction (the oldest that has not committed) always runs,
 * so that a run gets past the breakpoint it stopped at: if nothing is in
 * flight, that is the first one to issue after this call. */
void pipeline_set_breakpoints(Pipeline* p, const uint32_t* pcs, int n);

/* True when ID holds the next instruction (issue limit or breakpoint) and
 * everything older has committed. cpu->pc is then that instruction's
 * address, and the state is exactly the single-cycle model's before it
 * runs: with issue_limit = N, after N instructions. */
bool pipeline_stopped(const Pipeline* p);

/* True if `s` holds an instruction (not a bubble) that did not fault. */
static inline bool slot_ok(const PipeSlot* s) {
    return s->valid && s->fault.status == CPU_RUNNING;
}

/* True if `s` will write (cls, reg) through the normal writeback path.
 * x0 is never "written", and serializing instructions write at commit. */
bool slot_writes(const PipeSlot* s, RegClass cls, uint32_t reg);

/* The registers `s` reads, three at most (REG_NONE for an unused slot). An
 * ecall reads a7 (the service) and a0 (its argument), as in the reference
 * implementation, unless the pipeline follows lab sheets 2 and 3. */
void slot_sources(const struct Pipeline* p, const PipeSlot* s, RegClass cls[3],
                  uint32_t reg[3]);
bool slot_is_ecall(const PipeSlot* s);

/* --diagram recording (pipeline_diagram.c) */
void pipeline_enable_diagram(Pipeline* p);
void diagram_record(Pipeline* p, uint64_t seq, uint32_t pc, uint32_t raw,
                    StageId stage);
void diagram_squash(Pipeline* p, uint64_t seq);
void pipeline_print_diagram(const Pipeline* p, FILE* out);

/* Pretty-printing (pipeline_state.c) */
void pipeline_print_state(const Pipeline* p, FILE* out);
/* What each stage holds in the coming cycle (the SimEngine's stage_views) */
int pipeline_stage_views(const Pipeline* p, PipelineStageView* views, int max);
/* The statistics block, exactly as the reference prints it, into buf */
void pipeline_format_stats(const Pipeline* p, const CPUState* cpu, char* buf,
                           size_t size);
/* --stats: where the cycles went, and lab sheet 3's summary line */
void pipeline_print_details(const Pipeline* p, const CPUState* cpu, FILE* out);
/* Both (the debugger's stats command) */
void pipeline_print_stats(const Pipeline* p, const CPUState* cpu, FILE* out);

#endif /* PIPELINE_STATE_H */
