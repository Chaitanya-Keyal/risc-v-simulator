# 02. The 5-stage pipeline

The pipeline runs the same instructions as the single-cycle machine, split
over five stages (IF, ID, EX, MEM, WB) joined by four latches. One call of
`pipeline_step()` is one clock cycle: it first takes a snapshot of the
latches and asks the hazard unit what to do this cycle, then runs the
stages backwards, WB first, each reading its input latch and overwriting
the next one. EX does not re-implement any instruction: it runs the
instruction's own single-cycle handler on a scratch `CPUState` that holds
only the instruction's operands. Loads and stores are the exception (EX
only computes the address; MEM does the access). Faults travel down the
latches and are raised in WB, so the state stays precise and wrong-path
instructions never fault. The course gave the latches, the frame of
`pipeline_step()` and the statistics; the five stage bodies,
`forward_mux()`, `run_handler()` and `predict_next()` are ours.

## Where the code is

| File | What | Written by |
|---|---|---|
| `pipeline/pipeline.h` | the latches, `PipelineState`, `PipelineStats` | course |
| `pipeline/pipeline.c` | `pipeline_step()`, `peek_id_slot()`, fault helpers, `pipeline_format_stats()` | course |
| `pipeline/pipeline.c` | `stage_wb()`, `stage_mem()`, `stage_ex()`, `run_handler()`, `forward_mux()`, `stage_id()`, `stage_if()`, `predict_next()` | ours |
| `pipeline/control.c` | `control_from_instr()`: what an instruction reads, writes, accesses (note 03) | ours |
| `pipeline/hazard_*.c` | the hazard units (note 03) | ours (`hazard_none.c` given) |
| `pipeline/bp_*.c` | the branch predictors (note 04) | ours (`not-taken` given) |

## 1. The stages

| Stage | Function | Work |
|---|---|---|
| IF | `stage_if()` | fetch the word at `fetch_pc`; pre-decode it to choose the next `fetch_pc` (`predict_next()`, note 04) |
| ID | `stage_id()` | decode, derive the control signals (`control_from_instr()`), read the source registers |
| EX | `stage_ex()` | take each operand from the register value or a forwarding latch; compute (through the handler), or compute a load/store address; resolve branches and jumps |
| MEM | `stage_mem()` | do the load or store |
| WB | `stage_wb()` | write the destination register; retire; raise a carried fault; end the run on the exit |

## 2. The latches

Each latch has `valid` (0 = bubble), the instruction's `pc` and raw word,
and a `PipeFault` (`status` is `CPU_RUNNING` when there is no fault). In
addition:

| Latch | Also carries |
|---|---|
| `IF_ID_Latch` | `pred_next`: the address IF fetched next (its prediction) |
| `ID_EX_Latch` | `handler`, the decoded `instr`, the control signals `ctrl`, `src1_val`/`src2_val`/`src3_val` read in ID, `pred_next` |
| `EX_MEM_Latch` | `handler` (for the mnemonic in a MEM fault message), `ctrl`, `alu_result` (the result, or a load/store address), `store_val`, `exit_requested` |
| `MEM_WB_Latch` | `ctrl`, `wb_val` (the ALU result or the loaded value), `exit_requested` |

`ctrl` (a `Control`, `pipeline/control.h`) is all the later stages need to
know about the instruction: the unified numbers of its sources and
destination, its memory operation and width, and whether it is a branch,
a jump or an `ecall` (note 03). `PipelineState` holds the four latches,
`fetch_pc`, `fetch_stopped`, the configuration (hazard unit, predictor),
the predictor's table `bp` and the statistics. `pipeline_reset()` zeroes
all of it, so every latch starts as a bubble, then sets `fetch_pc` to the
entry point and resets the predictor's table.

## 3. One clock cycle: `pipeline_step()`

```c
CPUStatus pipeline_step(PipelineState *p, CPUState *cpu, Memory *mem) {
    if (cpu->status != CPU_RUNNING) return cpu->status;
    cpu->cycle_count++;

    /* Start-of-cycle snapshot + hazard unit decision for this cycle. */
    const PipelineState cur = *p;
    HazardInput hin;
    hin.id  = peek_id_slot(&cur.if_id);
    hin.ex  = slot_of(cur.id_ex.valid,  &cur.id_ex.fault,  &cur.id_ex.ctrl);
    hin.mem = slot_of(cur.ex_mem.valid, &cur.ex_mem.fault, &cur.ex_mem.ctrl);
    hin.wb  = slot_of(cur.mem_wb.valid, &cur.mem_wb.fault, &cur.mem_wb.ctrl);
    HazardDecision hz = {0, FWD_NONE, FWD_NONE, FWD_NONE};
    p->cfg.hazard->decide(&hin, &hz);

    if (stage_wb(p, cpu)) return cpu->status;

    ExOutcome o = {0, 0, 0};
    if (stage_mem(p, mem)) {
        /* A load/store just faulted: the instruction behind it in EX is
         * younger and must not execute. */
        p->ex_mem.valid = 0;
        o.stop = 1;
    } else {
        stage_ex(p, cpu, mem, &cur, &hz, &o);
    }

    /* A redirect or stop squashes ID anyway, so a stall only matters
     * when neither happened. */
    int stall = hz.stall && !o.redirect && !o.stop && hin.id.valid;
    if (stall) p->stats.stalls++;

    stage_id(p, cpu, o.redirect || o.stop, o.redirect, stall);
    stage_if(p, mem, &o, stall);

    cpu->pc = p->fetch_pc;
    return cpu->status;
}
```

The cycle is counted first, so the last cycle (the one in which WB ends
the run) is counted too. `ExOutcome` is what EX (or a MEM fault) tells
the two front stages: `redirect` with a `target` (the instructions in ID
and IF are on a wrong path), or `stop` (an exit or a fault is on its way
to WB: squash ID, fetch nothing more).

### Why the stages run backwards

In hardware all four latches load at the same clock edge: every stage
reads the value its input latch had during the cycle, and the new values
appear together. Software updates one latch at a time. Running WB, MEM,
EX, ID, IF in that order means each stage reads its input latch before
the stage behind it overwrites it: MEM reads EX/MEM before EX writes it,
EX reads ID/EX before ID writes it, and so on. Run front to back, IF would
overwrite IF/ID before ID had read it, and an instruction would move
through all five stages in one cycle.

### Why the snapshot `cur`

Running backwards is not enough for two readers that need a latch AFTER
its writer has already run in this cycle:

* **Forwarding.** EX takes a forwarded operand from EX/MEM (the
  instruction now in MEM) or MEM/WB (the instruction now in WB). By the
  time `stage_ex()` runs, `stage_mem()` has already replaced MEM/WB with
  the instruction moving from MEM to WB, and `stage_ex()` itself clears
  EX/MEM (`memset`) before it computes its operands. `forward_mux()`
  therefore reads `cur.ex_mem.alu_result` and `cur.mem_wb.wb_val`, the
  values as they were at the start of the cycle.
* **The hazard unit** must judge the stages as they are during this
  cycle, so it is asked once, before any stage runs, about `cur`.

### Why the hazard decision comes first

The decision (stall? forward from where?) depends only on which
instructions are in which stage, never on data values. Taking it once at
the start, on the snapshot, is the software version of a combinational
hazard unit that looks at the pipeline registers during the cycle. The
pipeline applies it: `stage_ex()` uses `hz.fwd1`-`hz.fwd3`; the stall goes
to `stage_id()` and `stage_if()`. Note 03 covers the units themselves.

## 4. Stage by stage

### WB: `stage_wb()`

```c
static int stage_wb(PipelineState *p, CPUState *cpu) {
    const MEM_WB_Latch *w = &p->mem_wb;
    if (!w->valid) return 0;

    /* A fault carried this far is on the correct path: it is raised now,
     * with pc left at the instruction that caused it. */
    if (has_fault(&w->fault)) {
        cpu->status = w->fault.status;
        cpu->fault_addr = w->fault.addr;
        snprintf(cpu->fault_msg, sizeof(cpu->fault_msg), "%s", w->fault.msg);
        cpu->pc = w->pc;
        return 1;
    }

    if (w->ctrl.dst != REG_NONE) unified_write(cpu, w->ctrl.dst, w->wb_val);
    p->stats.retired++;

    if (w->exit_requested) {
        cpu->status = CPU_ECALL_EXIT;
        cpu->pc = w->pc;
        return 1;
    }
    return 0;
}
```

WB is the only stage that writes the register file (`unified_write()`
picks the x or f file from the unified number, note 03). An instruction
counts as retired here, after its write. A fault is raised instead of the
write, so the faulting instruction is not counted as retired. Returning
1 makes `pipeline_step()` return at once: nothing else happens in that
last cycle.

### MEM: `stage_mem()`

```c
    w->valid = x->valid;
    if (!x->valid) return 0;
    w->pc = x->pc;
    w->raw = x->raw;
    w->fault = x->fault;
    w->ctrl = x->ctrl;
    w->wb_val = x->alu_result;
    w->exit_requested = x->exit_requested;

    /* An instruction that is carrying a fault does nothing. */
    if (has_fault(&x->fault) || x->ctrl.mem_op == MEMOP_NONE) return 0;

    uint32_t addr = x->alu_result;
    MemStatus status;
    if (x->ctrl.mem_op == MEMOP_LOAD) {
        uint32_t loaded = 0;
        status = mem_load(mem, addr, x->ctrl.mem_size, &loaded);
        w->wb_val = extend_load(loaded, x->ctrl.mem_size, x->ctrl.mem_unsigned);
    } else {
        status = mem_store(mem, addr, x->ctrl.mem_size, x->store_val);
    }
    if (status != MEM_OK) {
        fault_set(&w->fault, CPU_MEM_FAULT, addr, "%s out of bounds at address 0x%08x",
                  x->handler->mnemonic, addr);
        return 1;
    }
    return 0;
```

Everything is copied forward and `wb_val` defaults to the ALU result.
Loads and stores use only `ctrl`: the width (`mem_size` 1, 2 or 4, from
funct3) and, for loads, sign or zero extension (`mem_unsigned`, set for
`lbu` and `lhu`); `flw` and `fsw` are 4-byte accesses like `lw` and `sw`.
An access outside memory sets a fault in MEM/WB, with the same message as
the single-cycle handlers (`lw out of bounds at address 0x80000000`), and
returns 1. The memory functions check the bounds before writing, so a
faulting store changes nothing.

### EX: `stage_ex()`

```c
static void stage_ex(PipelineState *p, CPUState *cpu, Memory *mem, const PipelineState *cur,
                     const HazardDecision *hz, ExOutcome *o) {
    const ID_EX_Latch *d = &p->id_ex;
    EX_MEM_Latch *x = &p->ex_mem;

    memset(x, 0, sizeof(*x));
    if (!d->valid) return;
    x->valid = 1;
    x->pc = d->pc;
    x->raw = d->raw;
    x->fault = d->fault;
    x->handler = d->handler;
    x->ctrl = d->ctrl;

    /* A fetch or decode fault travels on to WB. Whatever was fetched
     * behind it is not part of the program. */
    if (has_fault(&d->fault)) {
        o->stop = 1;
        return;
    }

    const Control *c = &d->ctrl;
    const uint32_t operand[3] = {
        forward_mux(d->src1_val, hz->fwd1, cur, &p->stats),
        forward_mux(d->src2_val, hz->fwd2, cur, &p->stats),
        forward_mux(d->src3_val, hz->fwd3, cur, &p->stats),
    };

    /* Loads and stores only compute their address here. The access itself
     * is the MEM stage's job. */
    if (c->mem_op != MEMOP_NONE) {
        x->alu_result = operand[0] + (uint32_t)d->instr.imm;
        x->store_val = operand[1];
        return;
    }

    uint32_t next_pc = run_handler(d, operand, cpu, mem, x, o);
    if (has_fault(&x->fault)) return;
```

(the rest, branch and jump bookkeeping, is in note 04). In order:

1. A bubble in ID/EX gives a bubble in EX/MEM.
2. An instruction that already carries a fault (from IF or ID) does not
   execute. It sets `stop`: whatever IF fetched behind it is not part of
   the program (a bad fetch or an illegal word means control went
   somewhere it should not).
3. The three operands go through `forward_mux()`:

   ```c
   static inline uint32_t forward_mux(uint32_t from_regfile, ForwardSel sel, const PipelineState *cur,
                               PipelineStats *stats) {
       switch (sel) {
           case FWD_EX_MEM:
               stats->forwards++;
               return cur->ex_mem.alu_result;
           case FWD_MEM_WB:
               stats->forwards++;
               return cur->mem_wb.wb_val;
           case FWD_NONE:
               break;
       }
       return from_regfile;
   }
   ```

   This is the multiplexer in front of each ALU input: the value read in
   ID, or a newer one from a latch, as the hazard unit chose.
4. A load or store only computes its address, `rs1 + imm`, and keeps
   the store data (`operand[1]`, i.e. rs2) in `store_val`.
5. Everything else runs its handler through `run_handler()` (section 5),
   which returns the address of the next instruction. A conditional
   branch then updates the predictor and the branch counters, a jump the
   `jal`/`jalr` counters, and if `next_pc` differs from the `pred_next`
   IF used, EX asks for a redirect (note 04).

### ID: `stage_id()`

```c
static void stage_id(PipelineState *p, const CPUState *cpu, int squash, int wrong_path, int stall) {
    const IF_ID_Latch *f = &p->if_id;
    ID_EX_Latch *d = &p->id_ex;

    memset(d, 0, sizeof(*d));
    if (squash) {
        if (wrong_path && f->valid) p->stats.squashed++;
        return;
    }
    if (stall || !f->valid) return;

    d->valid = 1;
    d->pc = f->pc;
    d->raw = f->raw;
    d->fault = f->fault;
    d->pred_next = f->pred_next;
    if (has_fault(&f->fault)) return; /* never fetched: nothing to decode */

    if (decode_instruction(f->raw, &d->instr, &d->handler) != DECODE_OK) {
        fault_set(&d->fault, CPU_ILLEGAL_INSTRUCTION, f->pc,
                  "unknown instruction 0x%08x at pc=0x%08x (no handler registered)", f->raw, f->pc);
        return;
    }
    control_from_instr(d->handler, &d->instr, &d->ctrl);

    /* WB has already run this cycle, so these are the values of every
     * instruction that has retired so far. */
    if (d->ctrl.src1 != REG_NONE) d->src1_val = unified_read(cpu, d->ctrl.src1);
    if (d->ctrl.src2 != REG_NONE) d->src2_val = unified_read(cpu, d->ctrl.src2);
    if (d->ctrl.src3 != REG_NONE) d->src3_val = unified_read(cpu, d->ctrl.src3);
}
```

* **Squash** (a redirect or a stop): ID/EX becomes a bubble. Only a
  redirect counts the instruction in `squashed`: it was on a wrong path.
  The instructions dropped behind an exit or a fault are not counted.
* **Stall**: ID/EX becomes a bubble and IF/ID is left as it is, so the
  same instruction is decoded again next cycle and reads the registers
  again, by then with newer values. That re-read is what makes a stall
  work.
* **Decode**: an unknown word becomes an `ILLEGAL_INSTRUCTION` fault
  carried in the latch (the same message as the single-cycle machine);
  otherwise the control signals are derived and the sources read.

### IF: `stage_if()`

```c
static void stage_if(PipelineState *p, const Memory *mem, const ExOutcome *o, int stall) {
    IF_ID_Latch *f = &p->if_id;

    if (o->stop) {
        f->valid = 0;
        p->fetch_stopped = 1;
        return;
    }
    if (o->redirect) {
        /* The instruction at fetch_pc, in IF this cycle, is on the wrong
         * path too: it is squashed without being fetched, and fetch
         * restarts at the right address in the next cycle. */
        p->stats.squashed++;
        f->valid = 0;
        p->fetch_pc = o->target;
        return;
    }
    if (stall) return; /* IF/ID keeps the instruction that ID could not take */
    if (p->fetch_stopped) {
        f->valid = 0;
        return;
    }

    uint32_t pc = p->fetch_pc;
    memset(f, 0, sizeof(*f));
    f->valid = 1;
    f->pc = pc;
    if (memory_read_word(mem, pc, &f->raw) != MEM_OK) {
        f->raw = 0;
        fault_set(&f->fault, CPU_MEM_FAULT, pc, "instruction fetch out of bounds at pc=0x%08x", pc);
    }
    f->pred_next = predict_next(p, pc, f->raw);
    p->fetch_pc = f->pred_next;
}
```

The order of the tests is the priority: a stop beats a redirect, which
beats a stall. A fetch outside memory does not stop anything here: the
fault is carried, because IF may well be on a wrong path. The fetched
word's prediction is stored with it (`pred_next`) and becomes the next
`fetch_pc`.

## 5. Reusing the single-cycle handlers: `run_handler()`

```c
static uint32_t run_handler(const ID_EX_Latch *d, const uint32_t operand[3], CPUState *cpu,
                            Memory *mem, EX_MEM_Latch *x, ExOutcome *o) {
    const Control *c = &d->ctrl;
    CPUState scratch;
    cpu_reset(&scratch, d->pc);
    scratch.next_pc = d->pc + 4;
    scratch.fcsr = cpu->fcsr;
    if (c->src1 != REG_NONE) unified_write(&scratch, c->src1, operand[0]);
    if (c->src2 != REG_NONE) unified_write(&scratch, c->src2, operand[1]);
    if (c->src3 != REG_NONE) unified_write(&scratch, c->src3, operand[2]);

    DecodedInstr instr = d->instr;
    d->handler->execute(&scratch, mem, &instr);

    if (scratch.status == CPU_ECALL_EXIT) {
        /* The exit is taken when it retires. Nothing behind it may run. */
        x->exit_requested = 1;
        o->stop = 1;
    } else if (scratch.status != CPU_RUNNING) {
        fault_set(&x->fault, scratch.status, scratch.fault_addr, "%s", scratch.fault_msg);
        o->stop = 1;
        return scratch.next_pc;
    }

    /* fcsr is read and written here, in EX, in program order: every older
     * instruction has already been through EX, and no younger one gets
     * there if this one stops the machine. */
    cpu->fcsr = scratch.fcsr;
    if (c->dst != REG_NONE) x->alu_result = unified_read(&scratch, c->dst);
    return scratch.next_pc;
}
```

A handler is written for the single-cycle machine: it reads its sources
from a `CPUState`, writes its result into it and sets `next_pc`. In EX,
the real register file is the wrong place to read from (a producer
ahead may not have written back; the right value may be a forwarded one)
and the wrong place to write to (only WB may write, in order). So the
handler gets a scratch `CPUState`:

* **In**: all zeros, except the instruction's declared sources, which
  hold the operands EX chose (register file or forwarded), `pc` (for
  `auipc`, `jal`, branches), `next_pc = pc + 4`, and the real `fcsr` (for
  the dynamic rounding mode and the flags).
* **Run** the handler unchanged.
* **Out**: the destination register of the scratch state is the result
  (into `alu_result`, written to the real file in WB), `next_pc` is the
  resolved next address (the branch outcome), the scratch `fcsr` holds
  the new rounding mode and flags, and the status says exit or fault.

Because the scratch state holds only the declared sources, a handler
cannot read a register the instruction did not declare. That makes the
declarations in `control_from_instr()` load-bearing: `ecall` must
declare `a7` and `a0`, `fmadd.s` its third source, or the handler would
read zeros (note 03).

**`fcsr` is read and written in EX, in program order.** Every older
instruction has already passed EX, so the `fcsr` an instruction sees is
exactly the one the single-cycle machine would show it. A younger
instruction cannot reach EX before an older one, and none reaches EX once
an older one has stopped the machine; on a fault, the scratch `fcsr` is
not copied back. No hazard logic is needed for `fcsr`.

**Why loads and stores bypass their handlers.** A load handler does the
address, the memory access and the register write in one call. Called in
EX, it would read memory a stage early and have the loaded value ready at
the end of EX, so the next instruction could take it from EX/MEM and the
load-use stall would never happen: the cycle counts would no longer be
those of a 5-stage pipeline, where the data arrives only at the end of
MEM. A bad address would also be found in EX instead of MEM. So for loads
and stores EX computes only the address, and `stage_mem()` does the
access itself, driven by `ctrl.mem_op`, `mem_size` and `mem_unsigned`.
That also covers `flw`/`fsw`, whose data is an f register: `ctrl` names
it with a unified number.

## 6. WB writes before ID reads

`stage_wb()` runs first in the cycle and `stage_id()` reads the register
file later in the same cycle. So a value written back in cycle t is seen
by an instruction decoded in cycle t: the usual "write in the first half
of the cycle, read in the second half" register file. Two consequences:

* A consumer three instructions after its producer needs no help at all:
  when the consumer is in ID, the producer is in WB.
  `tests/programs/timing/distance_3.s` runs in 12 cycles with 0 stalls
  under all three hazard units.
* The stall unit waits only while a producer is in EX or MEM; a producer
  in WB is already in the register file. Without this ordering every
  stall would be one cycle longer (note 03).

## 7. Faults: carried, raised in WB

A `PipeFault` (status, address, message) rides in each latch. Where each
kind is found:

| Fault | Found in | By |
|---|---|---|
| fetch outside memory | IF | `stage_if()` (`MEM_FAULT`) |
| word with no handler | ID | `stage_id()` (`ILLEGAL_INSTRUCTION`) |
| unknown CSR, reserved rounding mode | EX | the handler, via `run_handler()` (`ILLEGAL_INSTRUCTION`) |
| load or store outside memory | MEM | `stage_mem()` (`MEM_FAULT`) |

Once an instruction carries a fault it does nothing more (EX does not
run it, MEM does not access memory), and it is raised only when it
reaches WB, with `cpu->pc` set to its address. What this guarantees:

* **Wrong-path instructions never fault.** Squashing happens only in IF
  and ID, so a faulting word that was fetched on a wrong path, or past
  the end of the program, disappears with its fault. This matters
  because IF keeps fetching past the final `ecall` into data or zeros.
* **Precise state.** When the fault is raised, every older instruction
  has retired (they were ahead of it), and no younger one has changed
  anything: registers are written only in WB, which younger instructions
  never reach; memory is written only in MEM; `fcsr` and the print
  system call act in EX, and no younger instruction gets to EX. The last
  point needs care for a MEM fault, because the next instruction is in EX
  in that very cycle: `pipeline_step()` evaluates MEM first, and when MEM
  faults it does not call `stage_ex()` at all, invalidates EX/MEM and
  sets `stop`.
* **The same final state as the single-cycle machine**: the same status,
  message, `pc`, registers and `fcsr`.

For example, `tests/programs/faults/precise_load_fault.s` has a `lw`
outside memory followed by a `mul`, an `fcvt.s.w`, an `fdiv.s` by zero
and an `addi`. Both machines end with `MEM_FAULT` at `pc = 0x00000010`,
`lw out of bounds at address 0x7ffffff0`, nothing after the load written
and no DZ flag.

## 8. The exit, and `fetch_stopped`

The exit `ecall` sets `CPU_ECALL_EXIT` in the scratch state.
`run_handler()` turns that into `exit_requested` in EX/MEM and `stop`:

* in the same cycle, ID is squashed (not counted) and IF stops:
  `fetch_stopped = 1`;
* the `ecall` goes through MEM (nothing to do) to WB, where it is counted
  as retired, `cpu->status` becomes `CPU_ECALL_EXIT` and `cpu->pc` its
  own address; `pipeline_step()` returns and `run_batch()` stops.

So the run ends exactly in the cycle the `ecall` retires: everything
ahead of it has finished, and nothing behind it has run.

`fetch_stopped` stays set for the rest of the run, so IF fetches nothing
more and `pipeline_stage_views()` shows IF as a bubble. The front of the
pipeline only drains. A fault stops fetching the same way (`o.stop`).

The print system call (`a7 = 1`) is not a stop: it prints in EX and the
pipeline goes on. That is safe because by the time an instruction is in
EX, every older instruction is known to complete without a fault (an
older fault would have stopped it from reaching EX). In
`tests/programs/timing/ecall_operands.s` the first `ecall` is in EX in
cycle 5, so its `42` appears in the trace just before the line of
cycle 6, although that `ecall` retires only in cycle 7.

## 9. What `cpu->pc` shows

| When | `cpu->pc` |
|---|---|
| during the run (after each cycle) | `fetch_pc`, the address IF fetches next |
| after the exit | the exit `ecall` (`stage_wb()`) |
| after a fault | the faulting instruction (`stage_wb()`); for a fetch fault, the address that could not be fetched |
| when `--max-cycles` stops the run | `fetch_pc` at that moment |

The first three match the single-cycle machine. The last one does not,
since the single-cycle machine shows the next instruction to execute.
With `tests/programs/timing/loop_predictors.s` and `--max-cycles 10`,
the pipeline prints `pc = 0x00000010` (IF fetched 0xc in cycle 10) and
the single-cycle machine `pc = 0x00000018`; both say `status = RUNNING`.

## 10. The statistics

`pipeline_format_stats()` prints, after `status` and `cycles`:

| Counter | Meaning | Incremented in | Graded |
|---|---|---|---|
| `cycles` | clock cycles | `pipeline_step()`, first thing (`cpu->cycle_count`) | yes |
| `retired` | instructions that completed WB | `stage_wb()`, after the write; never for a faulting instruction | yes |
| `CPI` | `cycles / retired` (0 if nothing retired) | computed when printed | no |
| `stalls` | cycles in which the hazard unit held ID | `pipeline_step()`, only when there is no redirect or stop and ID holds a valid instruction | yes |
| `forwards` | operands taken from EX/MEM or MEM/WB | `forward_mux()`, once per forwarded operand | no |
| `branches` | conditional branches resolved | `stage_ex()` | yes |
| `mispredicts` | branches whose resolved next pc differed from `pred_next` | `stage_ex()` | yes |
| `accuracy` | `100 x (branches - mispredicts) / branches`, 100.0% with no branches | computed when printed | no |
| `jal`, `jalr` | jumps resolved | `stage_ex()`, by opcode | yes |
| `redirects` | EX found `next_pc != pred_next` (mispredicted branches and `jalr`) | `stage_ex()` | yes |
| `squashed` | wrong-path instructions discarded | `stage_id()` (the one in ID) and `stage_if()` (the one in IF) | yes |

"Graded" is what the course's evaluator compares. Everything counted in
`stage_ex()` counts only instructions that reach EX, and an instruction
reaches EX only on the correct path, so wrong-path branches and jumps are
never counted.

## 11. Two identities

For every pipeline run that reaches its exit:

```
cycles   = retired + 4 + stalls + 2 x redirects
squashed = 2 x redirects
```

Check on the evaluator's sample: 69 + 4 + 6 + 2 x 3 = 85 cycles, and
squashed = 6 = 2 x 3.

**Why the cycle count adds up.** Look at what WB does in each cycle: it
retires an instruction or it holds a bubble. The run ends in the cycle the
exit `ecall` retires, so `cycles = retired + (cycles with a bubble in
WB)`. Before the `ecall` retires, bubbles reach WB from exactly three
sources:

1. **Filling the pipeline.** The first instruction is fetched in cycle 1
   and reaches WB in cycle 5: WB is empty in cycles 1 to 4.
2. **Stalls.** A stall cycle sends one bubble into EX, which reaches WB
   two cycles later: one bubble per counted stall.
3. **Redirects.** A redirect squashes the instructions in ID and IF; they
   become two bubbles: two per redirect.

Nothing else empties a slot on the correct path: IF fetches in every
cycle unless it is stalled, redirected or stopped, and the only stop in
such a run is the `ecall` itself, whose bubbles come after it. This is
also why `pipeline_step()` does not count a stall in a cycle with a
redirect or a stop: the redirect has already emptied ID, so there is no
instruction to hold and no extra bubble; counting it would break the sum.
(`tests/programs/timing/stall_in_redirect_cycle.s` is that case.)

**Why `squashed` is exactly twice `redirects`.** In a redirect cycle,
`stage_if()` counts the instruction at `fetch_pc` every time, and
`stage_id()` counts the one in IF/ID when it is valid. It always is: the
branch or jump left ID in the previous cycle, so IF fetched the word
behind it then (a branch cannot leave ID during a stall, and an earlier
redirect or stop would have squashed the branch itself).

**Runs that end otherwise.** A run that ends in a fault takes one more
cycle than the formula, `cycles = retired + 5 + stalls + 2 x redirects`,
because the faulting instruction spends its WB cycle without being
counted as retired; every run of the programs in
`tests/programs/faults/` that ends in a fault fits it (for example
`illegal_word.s`: 2 retired, 7 cycles; `fetch_out_of_range.s`: 5 retired,
1 redirect, 12 cycles), and `simlib.counter_problems()` checks it on
every run of the tests that ends in a fault. A run stopped by
`--max-cycles` fits neither, since instructions are still in flight.

## 12. Reading the pipeline diagrams

Notes 03 and 04 draw the cycle-by-cycle diagrams of the programs in
`tests/programs/timing/`. They are the `--trace` output turned sideways:
one row per instruction, one column per cycle, and

```
F = IF   D = ID   X = EX   M = MEM   W = WB
a letter repeated   held in that stage (a stall: D D, with F F behind it)
x in the first column   squashed by a redirect (counted in `squashed`)
- in the first column   fetched behind the exit and dropped (not counted)
```

Each row starts with the instruction's address (hex). The straight-line
program, `tests/programs/timing/straight_line.s`, under any hazard unit:

```
                                        1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1
  000 addi t0, x0, 1  F D X M W
  004 addi t1, x0, 2    F D X M W
  008 addi t2, x0, 3      F D X M W
  00c addi a7, x0, 10       F D X M W
  010 nop                     F D X M W
  014 nop                       F D X M W
  018 ecall                       F D X M W
- 01c (past the code)               F D
- 020 (past the code)                 F
```

7 instructions, 7 + 4 = 11 cycles. In cycle 9 the `ecall` is in EX: it
stops fetching and squashes the word at 0x1c in ID. In the trace, IF
still shows 0x20 for that cycle, but `stage_if()` returns at the stop
test before fetching it, and from cycle 10 on IF is a bubble:

```
[cycle     9] IF 0x00000020 | ID 0x0000001c | EX 0x00000018 | MEM 0x00000014 | WB 0x00000010
[cycle    10] IF ---------- | ID ---------- | EX ---------- | MEM 0x00000018 | WB 0x00000014
[cycle    11] IF ---------- | ID ---------- | EX ---------- | MEM ---------- | WB 0x00000018
```

Likewise, during a stall the trace keeps showing the held address in IF
(the `F F` in the diagrams), but `stage_if()` fetches nothing until the
stall ends.
