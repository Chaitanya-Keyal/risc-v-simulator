# Pipeline - five stages, latches and the clock

## In short

`pipeline/` is the classic in-order 5-stage pipeline: IF, ID, EX, MEM, WB,
with an IF/ID, ID/EX, EX/MEM and MEM/WB latch between them. Each latch is a
`PipeSlot`: one instruction plus everything later stages need. One call to
`pipeline_cycle()` is one clock cycle. The stages run back to front (WB, MEM,
EX, ID, IF); each reads the latch in front of it as it was at the start of
the cycle (`cur`) and writes the latch behind it (`next`), and at the end
`cur = next`, like hardware registers loading on one clock edge. EX holds
functional units with different latencies (int 1, FP add 4, multiply 7,
divide 25 cycles), so an instruction can sit in EX for several cycles while
younger ones pass it. Faults are raised only in WB, so wrong-path
instructions never fault and the final state always equals the single-cycle
model's.

`./rvsim prog.s --pipeline` runs it in batch mode. By default it is the
pipeline of simulator lab sheet 2 (no forwarding, no prediction, branches
and jumps resolved in EX with a 1-cycle flush); `--pipeline-forward` adds lab
sheet 3's forwarding unit and load-use detection; both reproduce their
sheet's reference figures exactly. `--bp NAME` adds a branch predictor.
labs.md maps the sheets' tasks to this code.

## Stages

| Stage | Function in `pipeline_stages.c` | Does |
|-------|---------------------------------|------|
| IF | `stage_if` | reads the word at `fetch_pc`, decodes it, asks the predictor (`predict_next`), sets `fetch_pc` to the guess |
| ID | `stage_id` | resolves the rounding mode, asks the hazard unit (`p->hazard->check`); if clear, reads the operands (`exec_read_operands`) into ID/EX; if not, holds the instruction (IF stalls too) |
| EX | `stage_ex` | applies forwarding (`forward`), runs `compute`, resolves branches (`resolve_control`), then holds the instruction for its unit's latency |
| MEM | `stage_mem` | does the load/store (`exec_memory_access`); a bad address becomes a fault in the slot |
| WB | `stage_wb` | commits: writes the register (`exec_commit`), runs a serializing instruction, or raises the slot's fault |

## The latch: `PipeSlot`

Defined in `pipeline_state.h`:

| Field | Meaning |
|-------|---------|
| `valid` | false means a bubble |
| `seq` | fetch number: program order, used to tell older from younger |
| `pc`, `raw`, `d`, `h` | the instruction, its decoded fields and its registry entry (`h` is NULL if fetch or decode failed) |
| `predicted_next` | where IF went after it; EX compares this with the real next pc |
| `prediction` | what the branch predictor returned, handed back on update |
| `fault` | a pending fault (fetch, illegal, bad rounding mode, memory), raised in WB |
| `x` | the `ExecCtx`: operand values from ID, results from EX and MEM |
| `latency`, `ex_done` | how many cycles it needs in EX, and the cycle in which it finishes |

`Pipeline` (same file) holds `cur` and `next` (the four latches),
`fu[]` (instructions still inside a functional unit), `fetch_pc`, the hazard
unit, the predictor, the unit latencies and the statistics.

## The cycle, and why the stages run backwards

```c
stage_wb(p, cpu, mem);   /* may end the program */
stage_mem(p, mem);
stage_ex(p);
stage_id(p, cpu);
stage_if(p, mem);
p->cur = p->next;        /* the clock edge */
```

Two reasons for this order:

1. **The register file is written in the first half of a cycle and read in
   the second.** WB runs first and writes the register file; ID runs later in
   the same cycle and reads the new value. With the forwarding unit an
   instruction can therefore leave ID in the cycle its producer is in WB.
   The naive unit (the lab sheet's) does not rely on this and waits until
   the producer has left WB.
2. **Later stages decide things earlier stages need.** EX finds a
   mispredicted branch and sets `p->redirect`; ID (squash the instruction in
   ID) and IF (fetch from the right address, in this same cycle) run after
   it.
   ID also needs to know where every older instruction will be next cycle,
   which `next` already says once WB, MEM and EX have run.

Because every stage writes `next` and reads `cur`, the order does not leak
values between stages within a cycle: EX's forwarding reads `cur.ex_mem` and
`cur.mem_wb`, the instructions in MEM and WB this cycle.

## One program, cycle by cycle

The examples in these notes use the forwarding unit and the 2-bit
predictor (`--hazard forwarding --bp 2bit`); plain `--pipeline` runs the lab
sheet's pipeline, without forwarding or prediction. `--diagram` prints the
textbook chart (one row per instruction in fetch order, one column per
cycle) for `docs/examples/pipeline_basics.s`:

```
$ ./rvsim docs/examples/pipeline_basics.s --pipeline --hazard forwarding --bp 2bit --diagram
------------------------- pipeline diagram ------------------------
first 14 instructions in fetch order, cycles 1-16
                                  1   2   3   4   5   6   7   8   9   10  11  12  13  14  15  16
0004 auipc s0, 0x0                IF  ID  EX  MEM WB
0008 addi s0, s0, -4                  IF  ID  EX  MEM WB
000c addi t0, zero, 5                     IF  ID  EX  MEM WB
0010 addi t1, zero, 7                         IF  ID  EX  MEM WB
0014 add t2, t0, t1                               IF  ID  EX  MEM WB
0018 sw t2, 0(s0)                                     IF  ID  EX  MEM WB
001c lw t3, 0(s0)                                         IF  ID  EX  MEM WB
0020 addi t4, t3, 1                                           IF  ID  ID  EX  MEM WB
0024 lui a7, 0x0                                                      IF  ID  EX  MEM WB
0028 addi a7, a7, 10                                                      IF  ID  EX  MEM WB
002c ecall                                                                    IF  ID  EX  MEM WB
0030 .word 0x00000000                                                             IF  ID  EX
0034 .word 0x00000000                                                                 IF  ID
0038 .word 0x00000000                                                                     IF
```

11 instructions in 16 cycles: 4 to fill the pipeline, 11 commits, and 1 bubble
for the load-use hazard (`addi t4` sits in ID twice, cycles 9 and 10):
16 = 11 + 1 stall + 0 flushes + 4. The `add` in cycle 7 gets `t1` from EX/MEM
and `t0` from MEM/WB. The last rows are the words after the program: zero
words, decoded as illegal, that flow on behind the exit `ecall` (as in the
lab sheet) and never commit, because the run ends when the `ecall` reaches
WB (see "Precise faults" below). A stall shows as a repeated stage, a
multi-cycle unit as a repeated `EX`, and a wrong-path instruction ends with
`squashed`. The chart covers the first 32 instructions and 64 cycles
(`DIAGRAM_ROWS`, `DIAGRAM_CYCLES` in `pipeline_state.h`).

`--trace` prints the same run one cycle per line instead. Cycles 7-10:

```
$ ./rvsim docs/examples/pipeline_basics.s --pipeline --hazard forwarding --bp 2bit --trace
[     7] IF 001c lw        ID 0018 sw        EX 0014 add       MEM 0010 addi      WB 000c addi
[     8] IF 0020 addi      ID 001c lw        EX 0018 sw        MEM 0014 add       WB 0010 addi
[     9] IF 0024 lui      (stall)  ID 0020 addi     (stall: load-use)  EX 001c lw        MEM 0018 sw        WB 0014 add
[    10] IF 0024 lui       ID 0020 addi      EX -              MEM 001c lw        WB 0018 sw
```

Each column shows the pc and mnemonic the stage handled that cycle. In
cycle 9 ID holds `addi`, IF is frozen on the next instruction, and a bubble
goes into EX (the `EX -` in cycle 10). The diagram draws the `lui` fetch only
once, in cycle 10, when IF/ID has room again; the trace shows IF waiting on
it in cycle 9. Without forwarding (plain `--pipeline`) the same program
takes 30 cycles (see 03-hazards-forwarding.md).

A longer chart with a branch loop, squashed wrong-path fetches and the FP
units comes from `./rvsim docs/examples/hazards.s --pipeline --hazard
forwarding --bp 2bit --diagram`. Two slices of it, cycles 8-19 and 16-33:

```
                                8   9   10  11  12  13  14  15  16  17  18  19
0010 add t2, t1, t1             MEM WB
0014 addi t3, t2, 1             EX  MEM WB
0018 lui t4, 0x0                ID  EX  MEM WB
001c addi t4, t4, 3             IF  ID  EX  MEM WB
0020 addi t4, t4, -1                IF  ID  EX  MEM WB
0024 bne t4, zero, 0x20                 IF  ID  EX  MEM WB
0028 fcvt.s.w ft0, t2                       IF  ID  squashed
0020 addi t4, t4, -1                            IF  ID  EX  MEM WB
0024 bne t4, zero, 0x20                             IF  ID  EX  MEM WB
0020 addi t4, t4, -1                                    IF  ID  EX  MEM WB
0024 bne t4, zero, 0x20                                     IF  ID  EX  MEM WB
0020 addi t4, t4, -1                                            IF  ID  squashed
0028 fcvt.s.w ft0, t2                                               IF  ID  EX
002c fcvt.s.w ft1, t3                                                   IF  ID
0030 fdiv.s ft2, ft0, ft1                                                   IF

                                16  17  18  19  20  21  22  23  24  25  26  27  28  29  30  31  32  33
0028 fcvt.s.w ft0, t2               IF  ID  EX  EX  EX  EX  MEM WB
002c fcvt.s.w ft1, t3                   IF  ID  EX  EX  EX  EX  MEM WB
0030 fdiv.s ft2, ft0, ft1                   IF  ID  ID  ID  ID  EX  EX  EX  EX  EX  EX  EX  EX  EX  EX
0034 fadd.s ft3, ft2, ft2                                   IF  ID  ID  ID  ID  ID  ID  ID  ID  ID  ID
```

The first `bne` is taken (back to the loop) but was predicted not taken, so
the `fcvt.s.w` fetched behind it is squashed in ID in cycle 12, the cycle
the `bne` is in EX, and IF fetches the loop's `addi` in that same cycle: one
lost cycle. The last `bne` falls through but was predicted taken, so the
`addi` fetched behind it is squashed. Each `fcvt.s.w` spends 4 cycles in the
FP adder (`EX EX EX EX`); the `fdiv.s` waits in ID for both, then occupies
the divider for 25 cycles while the `fadd.s` waits in ID for its result.

## Multi-cycle EX: functional units

Every instruction goes through one of four units (`unit` in its registry
entry, latencies in `functional_units.c`):

| Unit | Instructions | Latency | Pipelined |
|------|--------------|---------|-----------|
| `int` | integer ALU, loads/stores (address), branches, FP moves, sign injection, `fclass` | 1 | yes |
| `fpadd` | `fadd`, `fsub`, `fmin`, `fmax`, `feq`/`flt`/`fle`, all `fcvt` | 4 | yes |
| `mul` | `mul*`, `fmul`, the four fused multiply-adds | 7 | yes |
| `div` | `div*`, `rem*`, `fdiv`, `fsqrt` | 25 | no |

In `stage_ex`, the instruction coming out of ID/EX computes its result at
once, gets `ex_done = cycle + latency - 1` and is added to `fu[]`. Every cycle
the instruction whose `ex_done` has arrived moves on to EX/MEM. The result is
known early, but nobody can use it before it reaches EX/MEM, which is what
makes the unit take `latency` cycles. ID guarantees that at most one
instruction finishes per cycle and that an unpipelined unit is never given a
second instruction (structural hazards, 03-hazards-forwarding.md).

Instructions can therefore finish out of program order: an `addi` issued
after an `fdiv` reaches WB long before it. That is safe because:

* RAW hazards make any reader wait for its producer;
* WAW hazards stop a fast instruction from overtaking a slow one that writes
  the same register;
* only loads and stores can still fault once they are in EX (an illegal or
  unfetchable word and an invalid rounding mode are caught before EX), and
  ID never lets an instruction finish EX before an older load or store that
  is still in a unit (`precise` stall, in `hazard_check_common()`). With
  the default latencies that cannot happen anyway, as loads and stores take
  the 1-cycle integer unit; it matters with `--latency int=3` or more,
  where a 1-cycle `fadd` could otherwise commit before an older faulting
  `lw` reached WB.

## Fetch and branch prediction

`predict_next()` decides where to fetch after each instruction:

| Instruction | Next fetch |
|-------------|------------|
| `jal` | the target (pc + immediate is known from the bits), except with `static-nt`: pc + 4 |
| conditional branch | target if the predictor says taken, else pc + 4 |
| `jalr` | pc + 4 (the target is in a register, unknown at fetch) |
| anything else | pc + 4 |

`static-nt` stands for no prediction hardware at all, the lab sheet's
pipeline: without a branch target buffer nothing is known at fetch, so IF
always continues at pc + 4 and EX redirects every taken branch and every
jump. The other predictors assume a target buffer that always hits.

`resolve_control()` in EX compares the real next pc with `predicted_next`.
If they differ, it sets `p->redirect`: ID squashes its instruction, and IF
fetches from the right address in the same cycle (as the lab sheet's IF
"fetches from redirect_pc if a flush is in progress this cycle"). The cost
is 1 cycle, the instruction squashed in ID, counted as one flush. The trace
marks it:

```
[    12] IF 0020 addi     (redirect)  ID 0028 fcvt.s.w (squashed)  EX 0024 bne ...
```

## Serializing instructions

`ecall`, `ebreak` and the CSR instructions do their work with the old
"whole machine" function at commit (WB), reading and writing registers,
`fcsr` and memory directly, as the lab sheet's WB calls the registry's
handler for `ecall`. Rules in `hazard_check_common()` make that safe:

1. Such an instruction leaves ID only when no older instruction is still in
   a functional unit. Older ones in EX/MEM or MEM/WB commit before it
   reaches WB, so the handler sees exactly the state the single-cycle model
   would.
2. Nothing younger leaves ID while a CSR instruction is in EX/MEM or MEM/WB:
   `fsrm` changes how later FP instructions round, and they read `frm` at
   issue.
3. `ecall` and `ebreak` do not hold younger instructions back (the lab
   sheet's `ecall` does not either). Only one that reads `a0` or `fa0`, which
   an `ecall` may write (read int, sbrk, read float, ...), waits until the
   `ecall` has committed. Memory needs no care: WB runs before MEM within a
   cycle, so a younger load or store sees what the handler did.

The waiting shows up as `serialize` (or `raw`) stall cycles. When the exit
`ecall` commits, `pipeline_cycle()` stops right after WB; the instructions
behind it never commit, and what they cost is not counted.

## Counting cycles: stalls and flushes

The statistics block ends with the lab sheets' summary line:

```
pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038 fwd_ex=0 fwd_mem=0 load_use=0
```

(`tests/sample1_sum_loop.s --pipeline`, lab sheet 2's reference figures.
`mode` is `stall` or `forward`, `fwd_ex`/`fwd_mem` count operands taken
from EX/MEM and MEM/WB, `load_use` the load-use stalls.)
Every cycle either retires an instruction, is lost to a stall (ID held an
instruction and sent a bubble into EX), is lost to a flush (ID's instruction
was squashed), or is one of the 4 cycles before the first instruction
reaches WB, so a program that ends with its exit `ecall` satisfies

    cycles = retired + stalls + flushes + 4        (108 = 53 + 40 + 11 + 4)

To make that exact, an instruction carries its own cost down the pipeline
(`PipeSlot.stalls`, `PipeSlot.flushed`) and the counters only grow when it
commits: an instruction fetched after the exit `ecall` may stall or
mispredict, but those cycles happen after the end. `tests/run_tests.py`
checks the identity for every program in every pipeline configuration.

## Precise faults

A slot that faulted (fetch out of range, unknown word, bad rounding mode, bad
data address) carries the fault down to WB. In `stage_wb`:

1. Every younger instruction (`seq` greater) still in a latch or unit is
   squashed (`squash_younger`) and fetching stops.
2. Older instructions still in a long-latency unit finish and commit
   normally ("draining").
3. When the pipeline is empty, the fault is applied: status, message, and
   `pc` = the faulting instruction.

`docs/examples/precise_fault.s` faults on a load while an older `fsqrt` is in
the divider. With forwarding, the fault reaches WB in cycle 14, the `fsqrt` commits in cycle
35, then the machine stops with `MEM_FAULT` at `pc = 0x18`, `ft1 = 3.0` and
the next `addi` not executed. That is the single-cycle model's final state.

A fault on the wrong path is squashed with everything else, so it never
happens. This matters constantly: after the final `ecall`, IF keeps fetching
past the end of the program (zero words, illegal), and those slots flow down
behind the `ecall` until the machine stops (the lab sheet warns about exactly
this: raise the fault in ID and the program dies before its `ecall` reaches
WB).

## Watchdog

If no instruction commits for 100,000 cycles (`WATCHDOG_CYCLES`), the
pipeline must be stuck, which would be a simulator bug, so it stops with
status `HALTED` and "internal error: pipeline made no progress". No test has
ever triggered it.

## Stopping at an instruction: the limit and breakpoints

Out-of-order completion means that at an arbitrary clock edge the state is
not one the single-cycle model is ever in: a younger `addi` may have
committed while an older `div` is still in its unit. Two features need such
a state anyway, and get it the same way: ID holds the next instruction
instead of issuing it (`hold_reason()` in `pipeline_stages.c`), the
instructions already issued finish, and when nothing is in flight
(`pipeline_stopped()`), `cpu->pc` is set to the held instruction. Everything
before it has committed, nothing from it on has started.

* **`--max-cycles N`** sets `issue_limit`: ID issues at most N instructions
  (`issued` counts them, minus any that a fault squashes). The run then stops
  with status `RUNNING` in exactly the state the single-cycle model has after
  N instructions, which is N of its cycles. A program therefore gets the
  same budget in every model; with a cycle budget the pipeline (CPI above 1)
  would stop long programs early.

  ```
  $ ./rvsim tests/programs/control/endless_loop.s --batch --max-cycles 242
  pc = 0x00000034
  status = RUNNING   cycles = 1099
    -> stopped: reached max cycle limit (242)
  instructions retired = 242   cycles = 1099   CPI = 4.541
  ```

  `--single-cycle` stops at the same `pc` with the same registers, after 242
  cycles.
* **Breakpoints** (`break`, then `run` in the debugger):
  `pipeline_set_breakpoints()` installs them for the run, and an instruction
  whose pc is one of them is held in ID. `tests/repl/divide_overtaken.s`
  with `break 0x14`: the `addi`s at 0x0c and 0x10 finished long before the
  `div` at 0x08, but the stop waits for the `div`:

  ```
  hit breakpoint at 0x00000014
  status = RUNNING   cycles = 31
  x7 /t2  =0x0000000e ...
  pc = 0x00000014
    ID   0x00000014  addi t5, zero, 3                 hold: breakpoint
    WB   0x00000008  div t2, t0, t1
  ```

  The single-cycle model stops there after 5 cycles with the same registers.
  The next `run` lets the held instruction go first (`release`), so a run
  gets past the breakpoint it stopped at. `step` counts clock cycles and
  ignores breakpoints. `tests/check_repl.py` checks every stop against the
  single-cycle model in every configuration.

## Seeing it

| How | Shows |
|-----|-------|
| `--diagram` (batch) | the instruction x cycle chart of the first 32 instructions (`pipeline_diagram.c`) |
| `--trace` (batch) | one line per cycle: what each stage handled, stalls, redirects, the instructions in units |
| `pipe` (debugger) | the same for the last cycle, with full disassembly (`hold: breakpoint` / `hold: limit` in ID while stopping) |
| `step` (debugger, pipeline) | one cycle, then the stage view |
| statistics block | CPI, stall cycles by kind, branch accuracy, squashed and forwarded counts |

## Demo

```bash
F="--hazard forwarding --bp 2bit"
./rvsim docs/examples/no_hazards.s --pipeline --diagram       # the lab sheet's ideal pipeline: 7 + 4 cycles
./rvsim tests/sample1_sum_loop.s --pipeline                   # the lab sheet's 108 / 40 / 11
./rvsim docs/examples/pipeline_basics.s --pipeline $F --diagram  # the chart above
./rvsim docs/examples/pipeline_basics.s --pipeline $F --trace    # the same, cycle by cycle
./rvsim docs/examples/hazards.s --pipeline $F --diagram       # loop, squashes, FP units
./rvsim docs/examples/precise_fault.s --pipeline $F --trace | tail -30
./rvsim docs/examples/precise_fault.s --batch                 # single-cycle: same state, 7 cycles
./rvsim tests/sample1_sum_loop.s            # then: step, step, step, pipe, run, stats
```

## Likely viva questions

* **Why simulate the stages in reverse order?** So each stage consumes its
  input latch before the earlier stage overwrites it, and so WB's register
  write is visible to ID in the same cycle (first-half write, second-half
  read). With separate `cur`/`next` latches, the order matters only for the
  register file and for the redirect signal.
* **What is in a pipeline register?** Everything later stages need: the
  instruction and decoded fields, operand values, the ALU result or address,
  the store value, the prediction, a pending fault. See `PipeSlot`.
* **How long does the pipeline take to fill, and what is the best CPI?** 4
  cycles before the first commit; then 1 instruction per cycle, CPI 1.
* **Why can instructions finish out of order, and why is it still
  correct?** Units have different latencies. RAW and WAW checks in ID
  preserve the data flow, and nothing may finish before an older load or
  store that can still fault.
* **How does the debugger stop at a breakpoint if instructions finish out
  of order?** The instruction at the breakpoint is not issued until
  everything older has committed, the way a serializing instruction waits.
  The same hold implements `--max-cycles`.
* **What makes a fault precise here?** Faults are only raised in WB.
  Everything younger is discarded, everything older is allowed to finish,
  and the pc is set to the faulting instruction.
* **Why does `ecall` have to wait?** It reads registers (`a0`, `a7`, `fa0`)
  directly and may write `a0`. Without serializing, an older instruction
  might not have written `a0` yet, or a younger one might already have read
  the old value.
* **What does a misprediction cost?** 1 cycle: the branch resolves in EX,
  the instruction in ID is the wrong one and is squashed, and IF fetches the
  right one in that same cycle. (If IF only learned the target at the end
  of the cycle, the instruction it fetched then would be lost too: 2
  cycles.)
* **Why does `cycles = retired + stalls + flushes + 4` hold?** Each cycle
  is either a commit, a bubble from a stall or a flush, or part of the
  initial fill; costs are counted when an instruction commits, so nothing
  after the exit is counted.

## Likely code changes

| Change | Where |
|--------|-------|
| a different latency or an unpipelined unit | `functional_units_default()` in `pipeline/functional_units.c`, or `--latency` (1-32) |
| a new unit (say, separate FP multiply and integer multiply) | add to `FuncUnit` in `core/isa_registry.h`, give it a row in `functional_units_default()`, set `.unit` in the registry entries |
| resolve branches in ID (1-cycle penalty) | move `resolve_control()` into `stage_id` after the operand read, and make the hazard check stall a branch until its operands can be read or forwarded into ID |
| stop fetching past `ecall` | in `stage_if`, set `fetch_blocked` after fetching a serializing instruction |
| a bigger `--diagram` | `DIAGRAM_ROWS` and `DIAGRAM_CYCLES` in `pipeline/pipeline_state.h` |
| change the watchdog | `WATCHDOG_CYCLES` in `pipeline/pipeline_stages.c` |
