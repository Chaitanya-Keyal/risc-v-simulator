# Pipeline - five stages, latches and the clock

## In short

`pipeline/` is the classic in-order 5-stage pipeline: IF, ID, EX, MEM, WB,
with an IF/ID, ID/EX, EX/MEM and MEM/WB latch between them. Each latch is a
`PipeSlot`: one instruction plus everything later stages need. One call to
`pipeline_cycle()` is one clock cycle. The stages run back to front (WB, MEM,
EX, ID, IF); each reads the latch in front of it as it was at the start of
the cycle (`cur`) and writes the latch behind it (`next`), and at the end
`cur = next`, like hardware registers loading on one clock edge. EX holds
four functional units (int, FP add, multiply, divide). By default each takes
1 cycle, as in lab sheet 5's pipeline; `--latency hp` gives Hennessy &
Patterson's multi-cycle units (FP add 4, multiply 7, divide 25 cycles, not
pipelined), and then an instruction can sit in EX for several cycles while
younger ones pass it. Faults are raised only in WB, so wrong-path
instructions never fault and the final state always equals the single-cycle
model's (except with hazard unit `none`, lab 2's pipeline, which reads
stale registers on purpose, as the reference implementation does).

The pipeline is the default model, and by default it is the finished one
of labs 4 and 5, which the course's evaluator runs: hazard unit `forward`,
predictor `2bit`, a mispredict costs 2 cycles, lab sheet 5's 1-cycle units.
Every option is independent (`--hazard stall` alone is `stall` + `2bit`).
`--lab N` (1-5) is only there to reproduce the course's per-lab sample
tests, as the reference implementation was a different program in each lab
(`apply_lab()` in `main.c`):

* `--lab 2`: hazard unit `none` (no stalls, no forwarding, so stale reads
  are possible) with `static-nt`, and lab 2's statistics block.
* `--lab 3`: no prediction (`static-nt`: no BTB, so `jal` also costs 2
  cycles), the hazard unit as given (default `forward`), lab 3's block.
* `--lab 1` is the single-cycle model, `--lab 4` and `--lab 5` the defaults.

`--single-cycle` is the reference. `./rvsim prog.s --pipeline` runs the
pipeline of simulator lab sheet 2 (hazard unit `stall` with the sheet's
3-latch stalling, no prediction, branches and jumps resolved in EX with a
1-cycle flush, `ecall` reading its registers at WB); `--pipeline-forward`
adds lab sheet 3's forwarding unit and load-use detection; both reproduce
their sheet's reference figures exactly. `--hazard none|stall|forward`,
`--predictor NAME` and `--mispredict-penalty 1|2` pick each part (given
explicitly they also override what `--lab N` or `--pipeline*` sets). labs.md
maps the sheets' tasks to this code.

## Stages

| Stage | Function in `pipeline_stages.c` | Does |
|-------|---------------------------------|------|
| IF | `stage_if` | reads the word at `fetch_pc`, decodes it, asks the predictor (`predict_next`), sets `fetch_pc` to the guess |
| ID | `stage_id` | resolves the rounding mode, asks the hazard unit (`p->hazard->check`); if clear, reads the operands (`exec_read_operands`; for `ecall`, `a7` and `a0`) into ID/EX; if not, holds the instruction (IF stalls too) |
| EX | `stage_ex` | applies forwarding (`forward`, also to an `ecall`'s `a7`/`a0`), runs `compute` and ORs its FP flags into `fcsr`, or does a CSR access (`exec_execute`), resolves branches (`resolve_control`), then holds the instruction for its unit's latency |
| MEM | `stage_mem` | does the load/store (`exec_memory_access`); a bad address becomes a fault in the slot |
| WB | `stage_wb` | commits: writes the register (`exec_commit`), runs `ecall` (with the `a7`/`a0` it read, `exec_commit_ecall`) or `ebreak`, or raises the slot's fault |

## The latch: `PipeSlot`

Defined in `pipeline_state.h`:

| Field | Meaning |
|-------|---------|
| `valid` | false means a bubble |
| `seq` | fetch number: program order, used to tell older from younger |
| `pc`, `raw`, `d`, `h` | the instruction, its decoded fields and its registry entry (`h` is NULL if fetch or decode failed) |
| `predicted_next` | where IF went after it; EX compares this with the real next pc |
| `prediction` | what the branch predictor returned, handed back on update |
| `fault` | a pending fault (fetch, illegal, bad rounding mode, illegal CSR access, memory), raised in WB |
| `x` | the `ExecCtx`: operand values from ID, results from EX and MEM |
| `latency`, `ex_done` | how many cycles it needs in EX, and the cycle in which it finishes |
| `executed`, `fcsr_before` | it has run its EX work, and the `fcsr` it found there (for a fault in an older instruction to restore) |

`Pipeline` (same file) holds `cur` and `next` (the four latches),
`fu[]` (instructions still inside a functional unit), `fetch_pc`, the hazard
unit, the predictor, the unit latencies and the statistics.

## The cycle, and why the stages run backwards

```c
stage_wb(p, cpu, mem);   /* may end the program */
stage_mem(p, mem);
stage_ex(p, cpu);        /* reads and writes fcsr */
stage_id(p, cpu);
stage_if(p, mem);
p->cur = p->next;        /* the clock edge */
```

Two reasons for this order:

1. **The register file is written in the first half of a cycle and read in
   the second.** WB runs first and writes the register file; ID runs later in
   the same cycle and reads the new value. An instruction can therefore
   leave ID in the cycle its producer is in WB: the `stall` unit only waits
   while the producer is in EX or MEM (2 stall cycles right behind it, 1 at
   distance 2), as in the reference. Lab sheet 2's 3-latch stalling
   (`--pipeline`, `--pipeline-forward`) does not rely on this and waits
   until the producer has left WB (3 cycles right behind it).
2. **Later stages decide things earlier stages need.** EX finds a
   mispredicted branch and sets `p->redirect`; ID (squash the instruction in
   ID) and IF (squash what it fetches this cycle and fetch from the right
   address next cycle, or with a 1-cycle penalty fetch from it at once) run
   after it.
   ID also needs to know where every older instruction will be next cycle,
   which `next` already says once WB, MEM and EX have run.

Because every stage writes `next` and reads `cur`, the order does not leak
values between stages within a cycle: EX's forwarding reads `cur.ex_mem` and
`cur.mem_wb`, the instructions in MEM and WB this cycle.

## One program, cycle by cycle

The examples in these notes use the default pipeline, the forwarding unit
and the 2-bit predictor (plain `--batch`, the same as `--hazard forward
--predictor 2bit`); `--pipeline` runs lab sheet 2's pipeline, without
forwarding or prediction. `--diagram` prints the textbook chart (one row
per instruction in fetch order, one column per cycle) after the dump, for
`docs/examples/pipeline_basics.s`:

```
$ ./rvsim docs/examples/pipeline_basics.s --batch --diagram
------------------------- pipeline diagram ------------------------
first 13 instructions in fetch order, cycles 1-15
                                  1   2   3   4   5   6   7   8   9   10  11  12  13  14  15
0004 lui s0, 0x0                  IF  ID  EX  MEM WB
0008 addi s0, s0, 0                   IF  ID  EX  MEM WB
000c addi t0, zero, 5                     IF  ID  EX  MEM WB
0010 addi t1, zero, 7                         IF  ID  EX  MEM WB
0014 add t2, t0, t1                               IF  ID  EX  MEM WB
0018 sw t2, 0(s0)                                     IF  ID  EX  MEM WB
001c lw t3, 0(s0)                                         IF  ID  EX  MEM WB
0020 addi t4, t3, 1                                           IF  ID  ID  EX  MEM WB
0024 addi a7, zero, 10                                                IF  ID  EX  MEM WB
0028 ecall                                                                IF  ID  EX  MEM WB
002c .word 0x00000000                                                         IF  ID  EX
0030 .word 0x00000000                                                             IF  ID
0034 .word 0x00000000                                                                 IF
```

10 instructions in 15 cycles: 4 to fill the pipeline, 10 commits, and 1 bubble
for the load-use hazard (`addi t4` sits in ID twice, cycles 9 and 10):
15 = 10 + 1 stall + 0 flushes + 4. (`la s0, x` is `lui` + `addi`, the
absolute address, as the reference assembles it. The small constants are
written `addi rd, zero, N`, one instruction each, as the course's programs
do: `li` would always be `lui` + `addi`, as in the handout.) The `add` in
cycle 7 gets `t1` from EX/MEM and `t0` from MEM/WB, and the `ecall` in
cycle 12 gets `a7` from EX/MEM (it reads `a7` and `a0` like any source
operand): 6 forwards in all. The last rows are the words after the program: zero
words, decoded as illegal, that flow on behind the exit `ecall` (as in the
lab sheet) and never commit, because the run ends when the `ecall` reaches
WB (see "Precise faults" below). A stall shows as a repeated stage, a
multi-cycle unit as a repeated `EX`, and a wrong-path instruction ends with
`squashed`. The chart covers the first 32 instructions and 64 cycles
(`DIAGRAM_ROWS`, `DIAGRAM_CYCLES` in `pipeline_state.h`).

`--trace` prints the same run one cycle per line instead, before the dump.
Cycles 7-10:

```
$ ./rvsim docs/examples/pipeline_basics.s --batch --trace
[cycle     7] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM 0x00000010 | WB 0x0000000c
[cycle     8] IF 0x00000020 | ID 0x0000001c | EX 0x00000018 | MEM 0x00000014 | WB 0x00000010
[cycle     9] IF 0x00000024 | ID 0x00000020 | EX 0x0000001c | MEM 0x00000018 | WB 0x00000014
[cycle    10] IF 0x00000024 | ID 0x00000020 | EX ---------- | MEM 0x0000001c | WB 0x00000018
```

This line is the course's reference ui/'s (`print_stage_line()` in
`ui/cli_display.c`), printed before each cycle: the pc each stage holds in
the coming cycle (`----------` for a bubble), from
`pipeline_stage_views()` in `pipeline_state.c` (IF is `fetch_pc`; a
multi-cycle instruction shows in EX while it is in its unit). It has no
notes: a stall shows as IF and ID keeping their pcs while EX gets a bubble
(cycles 9 to 10: `lw` is in EX in cycle 9, so `addi` waits in ID). The
debugger's `step` and `pipe` name it (`ID ... stall: load-use`, `IF ...
stall`), as `--diagram` does with the repeated `ID`. Without forwarding
(`--pipeline`) the same program takes 26 cycles (see
03-hazards-forwarding.md).

A longer chart with a branch loop, squashed wrong-path fetches and the FP
units comes from `./rvsim docs/examples/hazards.s --batch --latency hp
--diagram`. Two slices of it, cycles 8-21 and 17-36:

```
                                8   9   10  11  12  13  14  15  16  17  18  19  20  21
0010 add t2, t1, t1             MEM WB
0014 addi t3, t2, 1             EX  MEM WB
0018 addi t4, zero, 3           ID  EX  MEM WB
001c addi t4, t4, -1            IF  ID  EX  MEM WB
0020 bne t4, zero, 0x1c             IF  ID  EX  MEM WB
0024 fcvt.s.w ft0, t2                   IF  ID  squashed
0028 fcvt.s.w ft1, t3                       IF  squashed
001c addi t4, t4, -1                            IF  ID  EX  MEM WB
0020 bne t4, zero, 0x1c                             IF  ID  EX  MEM WB
001c addi t4, t4, -1                                    IF  ID  EX  MEM WB
0020 bne t4, zero, 0x1c                                     IF  ID  EX  MEM WB
001c addi t4, t4, -1                                            IF  ID  squashed
0020 bne t4, zero, 0x1c                                             IF  squashed
0024 fcvt.s.w ft0, t2                                                   IF  ID  EX  EX
0028 fcvt.s.w ft1, t3                                                       IF  ID  EX

                                17  18  19  20  21  22  23  24  25  26  27  28  29  30  31  32  33  34  35  36
0024 fcvt.s.w ft0, t2               IF  ID  EX  EX  EX  EX  MEM WB
0028 fcvt.s.w ft1, t3                   IF  ID  EX  EX  EX  EX  MEM WB
002c fdiv.s ft2, ft0, ft1                   IF  ID  ID  ID  ID  EX  EX  EX  EX  EX  EX  EX  EX  EX  EX  EX  EX
0030 fadd.s ft3, ft2, ft2                                   IF  ID  ID  ID  ID  ID  ID  ID  ID  ID  ID  ID  ID
```

The first `bne` is taken (back to the loop) but was predicted not taken
(the 2-bit counter starts at weakly not taken), so in cycle 11, the cycle
the `bne` is in EX, the `fcvt.s.w` in ID and the one IF fetches are both
squashed, and IF fetches the loop's `addi` in cycle 12: two lost cycles.
The last `bne` falls through but was predicted taken, so the `addi` and
`bne` fetched behind it are squashed. Each `fcvt.s.w` spends 4 cycles in the
FP adder (`EX EX EX EX`); the `fdiv.s` waits in ID for both, then occupies
the divider for 25 cycles while the `fadd.s` waits in ID for its result.
Without `--latency hp` the first slice is the same, but every FP
instruction has one `EX`, each gets its operands forwarded like an `add`,
and the program ends in cycle 27 instead of 56.

## Multi-cycle EX: functional units

Every instruction goes through one of four units (`unit` in its registry
entry, latencies in `functional_units.c`):

| Unit | Instructions | Latency (default / `--latency hp`) | Pipelined |
|------|--------------|---------|-----------|
| `int` | integer ALU, loads/stores (address), branches, CSR instructions, FP moves, sign injection, `fclass` | 1 / 1 | yes |
| `fpadd` | `fadd`, `fsub`, `fmin`, `fmax`, `feq`/`flt`/`fle`, all `fcvt` | 1 / 4 | yes |
| `mul` | `mul*`, `fmul`, the four fused multiply-adds | 1 / 7 | yes |
| `div` | `div*`, `rem*`, `fdiv`, `fsqrt` | 1 / 25 | no |

The default is lab sheet 5's pipeline, where every instruction, FP and M
included, spends one cycle in EX. `--latency hp` is Hennessy & Patterson's
(Appendix C) units, an extension beyond the sheet; `--latency U=N,...`
(1-32) sets single units, and a second `--latency` changes only the units
it names (`--latency hp --latency div=5`).

In `stage_ex`, the instruction coming out of ID/EX computes its result at
once, gets `ex_done = cycle + latency - 1` and is added to `fu[]`. Every cycle
the instruction whose `ex_done` has arrived moves on to EX/MEM. The result is
known early, but nobody can use it before it reaches EX/MEM, which is what
makes the unit take `latency` cycles. ID guarantees that at most one
instruction finishes per cycle and that an unpipelined unit is never given a
second instruction (structural hazards, 03-hazards-forwarding.md).

With all latencies 1 (the default) instructions leave EX in program order
and the structural, WAW and precise checks below never fire. With
`--latency`, instructions can finish out of program order: an `addi` issued
after an `fdiv` reaches WB long before it. That is safe because:

* RAW hazards make any reader wait for its producer;
* WAW hazards stop a fast instruction from overtaking a slow one that writes
  the same register;
* an illegal or unfetchable word and an invalid rounding mode are caught
  before EX, and ID never lets an instruction finish EX before an older
  load or store that is still in a unit (`precise` stall, in
  `hazard_check_common()`), as a load or store only finds a bad address in
  MEM. With the default latencies, and with `hp`, that cannot happen
  anyway, as loads and stores take the 1-cycle integer unit; it matters
  with `--latency int=3` or more, where a 1-cycle `fadd` could otherwise
  commit before an older faulting `lw` reached WB;
* `fcsr` is changed in EX, which instructions enter in program order, so the
  flags never depend on the order instructions finish in.

## Fetch and branch prediction

`predict_next()` decides where to fetch after each instruction:

| Instruction | Next fetch |
|-------------|------------|
| `jal` | the target (pc + immediate is known from the bits), except with `static-nt`: pc + 4 |
| conditional branch | target if the predictor says taken, else pc + 4 |
| `jalr` | pc + 4 (the target is in a register, unknown at fetch) |
| anything else | pc + 4 |

`static-nt` stands for no prediction hardware at all, the pipeline of labs
2 and 3 (`--lab 2`, `--lab 3`, and also `--pipeline` and
`--pipeline-forward`): without a
branch target buffer nothing is known at fetch, so IF always continues at
pc + 4 and EX redirects every taken branch and every jump. The other
predictors (`not-taken`, `btfn`, `1bit`, `2bit`, `static-t`, `gshare`)
assume a target buffer that always hits, so `jal` is free; `not-taken`
guesses the same direction as `static-nt` but keeps the free `jal`.

`resolve_control()` in EX compares the real next pc with `predicted_next`.
If they differ, it sets `p->redirect` and the branch or jump counts as one
redirect. What it costs depends on when IF hears about it:

* **2 cycles (the default: labs 2 to 5, lab sheet 4).** The new pc reaches IF at the
  clock edge, so ID's instruction and the one IF fetches in this cycle are
  both on the wrong path and squashed; the target is fetched in the next
  cycle. In the trace (`hazards.s --batch --trace`, the first `bne` is in EX
  in cycle 11) cycle 12 has two bubbles, and IF is at the target 0x1c:

  ```
  [cycle    11] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM 0x0000001c | WB 0x00000018
  [cycle    12] IF 0x0000001c | ID ---------- | EX ---------- | MEM 0x00000020 | WB 0x0000001c
  ```

  (The debugger's `step` after cycle 11 marks IF and ID `squashed`.)

* **1 cycle (`--pipeline`, `--pipeline-forward`, or `--mispredict-penalty
  1`).** IF fetches from the right address in the same cycle (as lab sheet
  2's IF "fetches from redirect_pc if a flush is in progress this cycle"),
  so only the instruction in ID is lost: in cycle 12 the target 0x1c is
  already in ID, with one bubble behind it:

  ```
  $ ./rvsim docs/examples/hazards.s --batch --mispredict-penalty 1 --trace
  [cycle    11] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM 0x0000001c | WB 0x00000018
  [cycle    12] IF 0x00000020 | ID 0x0000001c | EX ---------- | MEM 0x00000020 | WB 0x0000001c
  ```

`stage_if()` does both (`p->late_redirect` picks). A redirect from WB (after a
serializing instruction; no handler causes one now) is always taken at once.

## Serializing instructions: `ecall` and `ebreak`

`ecall` and `ebreak` do their work with the old "whole machine" function at
commit (WB), as the lab sheet's WB calls the registry's handler for `ecall`.
But `ecall` reads `a7` (the service) and `a0` (its argument) as source
operands, as the reference implementation does (`slot_sources()` in
`pipeline_state.c`): in ID, through the hazard unit (they can stall it) and
forwarding in EX (counted in `forwards`), and the handler uses the values
read (`exec_commit_ecall()` in `core/exec.c`). With hazard unit `none` they
can be stale, exactly as in the reference's lab 2. Anything else a handler
reads (`a1`, `a2`, `fa0`, memory) comes straight from the machine at WB.
`--pipeline` and `--pipeline-forward` keep the lab sheets' `ecall`, which
reads `a7` and `a0` at WB too. Rules in `hazard_check_common()` make the
work at WB safe (the `none` unit keeps only the first,
`hazard_check_units()`):

1. Such an instruction leaves ID only when no older instruction is still in
   a functional unit. Older ones in EX/MEM or MEM/WB commit before it
   reaches WB, so the handler sees exactly the state the single-cycle model
   would. (With 1-cycle units nothing is ever still in a unit, so this only
   costs cycles with `--latency`.)
2. They do not hold younger instructions back (the lab sheet's `ecall` does
   not either). Only one that reads `a0` or `fa0`, which an `ecall` may
   write (read int, sbrk, read float, ...), waits until the `ecall` has
   committed. Memory needs no care: WB runs before MEM within a cycle, so a
   younger load or store sees what the handler did.

The waiting shows up as `serialize` (or `raw`) stall cycles. When the exit
`ecall` commits, `pipeline_cycle()` stops right after WB; the instructions
behind it never commit, and what they cost is not counted.

The CSR instructions (`csrrw` ... `csrrci`, so `fsflags`, `frflags`, `fsrm`,
`frcsr`, `csrr`, ...) are not serializing any more (lab sheet 5). Their
registry entry has a `csr` function (`CsrFn`) instead of `compute`: it runs
in EX, in program order, with the forwarded `rs1`, reads and writes the CSR
there and leaves the old value in `x.result`, which is written to `rd` in WB
and forwarded like any result. Nothing waits for them to commit. That works
because `fcsr` is only ever read and written in EX: FP flags are ORed in
there too, and the dynamic rounding mode, read in ID, is read after any
older `fsrm` has run EX (EX runs before ID within a cycle). A CSR read of
`instret` in EX adds the older instructions still in flight, so it gives the
single-cycle value.

## Counting cycles: stalls and flushes

Every pipeline batch run (and the debugger's `stats`) prints the reference
implementation's statistics block (`pipeline_format_stats()` writes it into
the engine's buffer, the reference ui/'s `run_batch()` prints it), after the
status line, which has the cycles. The course's evaluator grades the
counters in it. By default it is the full block; `--lab 2` and `--lab 3`
print those labs' (`StatsStyle` in `pipeline_state.h`):

| Lab | Block |
|-----|-------|
| 2 | `pipeline = 5-stage, no hazard handling`, retired, CPI, redirects, squashed |
| 3 | `pipeline = 5-stage, hazard unit 'X'`, retired, CPI, stalls, forwards, redirects, squashed |
| 4, 5 (default) | `pipeline = 5-stage, hazard unit 'X', predictor 'Y'`, retired, CPI, stalls, forwards, branches, mispredicts, accuracy (100.0% with no branches), jal, jalr, redirects, squashed |

`--stats` adds the details after the dump (`pipeline_print_details()`,
called from `console_batch_extras()` in `app/console.c`: a cycles line with
the identity below, stall kinds, forwarding paths, EX units, the predictor
in labs 2 and 3), then lab sheet 3's summary line; `--pipeline` and
`--pipeline-forward` always print them (in the full block's form). For
`tests/t1_counted_loop.s --batch --stats` (lab sheet 4's program):

```
status = ECALL_EXIT   cycles = 45
pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
retired         = 37
CPI             = 1.216
stalls          = 0
forwards        = 23
branches        = 10
mispredicts     = 2
accuracy        = 80.0%
jal             = 0
jalr            = 0
redirects       = 2
squashed        = 4
cycles          = 45 = retired + 4 + 2 x redirects + stalls
stall kinds     = raw 0, load-use 0, waw 0, structural 0, serialize 0, precise 0
forwarded from  = EX/MEM 13, MEM/WB 10
EX units        = int 1, fpadd 1, mul 1, div 1 (not pipelined)
pipeline: mode=forward cycles=45 retired=37 stalls=0 flushes=4 CPI=1.216 fwd_ex=13 fwd_mem=10 load_use=0
```

and for `tests/sample1_sum_loop.s --pipeline` the summary line is lab sheet
2's reference figures:

```
pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038 fwd_ex=0 fwd_mem=0 load_use=0
```

(`mode` is the hazard unit, `none`, `stall` or `forward`; `flushes` the
cycles lost to redirects, penalty x redirects; `fwd_ex`/`fwd_mem` count
operands taken from EX/MEM and MEM/WB, the `ecall`'s `a7` and `a0`
included, `load_use` the load-use stalls. `squashed` counts only the
instructions redirects throw away, not those a fault drops. With
`static-nt` (`--lab 2`, `--lab 3`, `--pipeline*`) there is no BTB, so `jal` is
fixed in EX too and `redirects` counts mispredicts + jal + jalr.)
Every cycle either retires an instruction, is lost to a stall (ID held an
instruction and sent a bubble into EX), is lost to a redirect (wrong-path
instructions were squashed: 2 cycles each by default, 1 with
`--pipeline`), or is one of the 4 cycles before the first instruction
reaches WB, so a program that ends with its exit `ecall` satisfies

    cycles = retired + stalls + flushes + 4        (108 = 53 + 40 + 11 + 4, 45 = 37 + 0 + 2 x 2 + 4)

To make that exact, an instruction carries its own cost down the pipeline
(`PipeSlot.stalls`, `PipeSlot.mispredicted`, `PipeSlot.squashed`) and the counters only grow when it
commits: an instruction fetched after the exit `ecall` may stall or
mispredict, but those cycles happen after the end. `tests/run_tests.py`
checks the identity for every program in every pipeline configuration.

## Precise faults

A slot that faulted (fetch out of range, unknown word, bad rounding mode, bad
data address) carries the fault down to WB. In `stage_wb`:

1. Younger instructions that already ran EX may have changed `fcsr` there
   (flags, a CSR write). `rollback_fcsr()` puts back the `fcsr` the oldest
   of them found (`fcsr_before`), which undoes all of them and keeps
   everything older did (`tests/programs/errors/fcsr_rollback*.s`).
2. Every younger instruction (`seq` greater) still in a latch or unit is
   squashed (`squash_younger`; not counted in `squashed`, which is only for
   redirects, as in the reference) and fetching stops.
3. Older instructions still in a long-latency unit finish and commit
   normally ("draining").
4. When the pipeline is empty, the fault is applied: status, message, and
   `pc` = the faulting instruction.

`docs/examples/precise_fault.s` faults on a load while an older `fsqrt` is in
the divider, so it needs `--latency hp`. Then the fault reaches WB in cycle
13, the `fsqrt` commits in cycle 34, and the machine stops with `MEM_FAULT`
at `pc = 0x14`, `ft1 = 3.0` (`--fregs` shows it) and the next `addi` not
executed. That is the
single-cycle model's final state. (With the default 1-cycle units the
`fsqrt` has committed before the load reaches WB, and the run stops in
cycle 10 in the same state.)

A fault on the wrong path is squashed with everything else, so it never
happens. This matters constantly: after the final `ecall`, IF keeps fetching
past the end of the program (zero words, illegal), and those slots flow down
behind the `ecall` until the machine stops (the lab sheet warns about exactly
this: raise the fault in ID and the program dies before its `ecall` reaches
WB).

## Watchdog

If no instruction commits for 100,000 cycles (`WATCHDOG_CYCLES`), the
pipeline must be stuck, which would be a simulator bug, so it stops with
status `HALTED` (the message "internal error: pipeline made no progress" is
in `fault_msg`, which the reference ui/ does not print for `HALTED`). No
test has ever triggered it.

## Stopping at an instruction: the limit and breakpoints

At an arbitrary clock edge the state is not one the single-cycle model is
ever in: some instructions are half done, and with multi-cycle units
(`--latency`) a younger `addi` may have committed while an older `div` is
still in its unit. Breakpoints need such
a state anyway: ID holds the next instruction instead of issuing it
(`hold_reason()` in `pipeline_stages.c`), the instructions already issued
finish, and when nothing is in flight (`pipeline_stopped()`), `cpu->pc` is
set to the held instruction. Everything before it has committed, nothing
from it on has started.

* **`--max-cycles N`** does not do this: it counts clock cycles, as the
  handout says, in both models. The reference ui/'s `run_batch()` steps
  while the status is `RUNNING` and `cycle_count < N`, then the run stops
  with status `RUNNING` wherever the pipeline is (half-done instructions
  included):

  ```
  $ ./rvsim tests/cli/endless_loop.s --batch --max-cycles 242
  pc = 0x00000038
  status = RUNNING   cycles = 242
    -> stopped: reached max cycle limit (242)
  pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
  retired         = 220
  CPI             = 1.100
  ```

  `--single-cycle` also stops after 242 cycles, but at `pc = 0x00000034`
  with 242 instructions done, so a cycle limit stops the models in
  different states (`tests/check_cli.py` checks both stop at 242).
* **Breakpoints** (`break`, then `run` in the debugger):
  `pipeline_set_breakpoints()` installs them for the run, and an instruction
  whose pc is one of them is held in ID. `tests/repl/divide_overtaken.s`
  with `--latency hp` and `break 0x14`: the `addi`s at 0x0c and 0x10
  finished long before the `div` at 0x08, but the stop waits for the `div`:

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
| `--trace` (batch) | one line per cycle, the reference ui/'s: the pc each stage holds in the coming cycle, `----------` for a bubble (no notes) |
| `pipe` (debugger) | what each stage held in the last cycle, with full disassembly and what it noted: stall (and its kind), squashed, redirect, fault, the instructions in units (`hold: breakpoint` in ID while stopping) |
| `step` (debugger, pipeline) | one cycle, then the same stage view |
| statistics block | the reference's block (by default CPI, stalls, forwards, branches, mispredicts, accuracy, jal, jalr, redirects, squashed; `--lab 2`/`--lab 3` their labs'); with `--stats` (always with `--pipeline*`) also, after the dump, stall kinds, forwarding paths, EX units and lab sheet 3's summary line |

## Demo

```bash
./rvsim docs/examples/no_hazards.s --pipeline --diagram       # lab sheet 2's ideal pipeline: 7 + 4 cycles
./rvsim tests/sample1_sum_loop.s --pipeline                   # lab sheet 2's 108 / 40 / 11
./rvsim tests/t1_counted_loop.s --batch --stats               # lab sheet 4's block: 45 cycles
./rvsim docs/examples/pipeline_basics.s --batch --diagram     # the chart above
./rvsim docs/examples/pipeline_basics.s --batch --trace       # the same, cycle by cycle
./rvsim docs/examples/hazards.s --batch --diagram             # loop, squashes, 1-cycle FP units
./rvsim docs/examples/hazards.s --batch --latency hp --diagram   # the H&P FP units
./rvsim docs/examples/hazards.s --batch --mispredict-penalty 1 --trace   # 1-cycle redirects
./rvsim docs/examples/precise_fault.s --batch --latency hp --trace | sed -n '/cycle  *10\]/,/cycle  *34\]/p'
./rvsim docs/examples/precise_fault.s --batch --single-cycle  # same state, 6 cycles
./rvsim tests/sample1_sum_loop.s            # debugger, the default pipeline; then: step, step, step, pipe, run, stats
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
  correct?** Only with `--latency`: the units then have different
  latencies (by default all take 1 cycle and finish in order). RAW and WAW
  checks in ID preserve the data flow, and nothing may finish before an
  older load or store that can still fault.
* **How does the debugger stop at a breakpoint if instructions finish out
  of order?** The instruction at the breakpoint is not issued until
  everything older has committed, the way a serializing instruction waits.
  (`--max-cycles` does not hold anything: it counts clock cycles, so it
  stops the pipeline mid-flight.)
* **What makes a fault precise here?** Faults are only raised in WB.
  Everything younger is discarded, everything older is allowed to finish,
  and the pc is set to the faulting instruction.
* **Why does `ecall` have to wait?** `a7` and `a0` it reads in ID like any
  operand (hazard unit and forwarding), but the handler runs at WB, reads
  any other register it needs (`a1`, `a2`, `fa0`) directly and may write
  `a0` or `fa0`. So it starts only when nothing older is still in a
  functional unit (everything older then commits first), and a younger
  instruction that reads `a0` or `fa0` waits until it has committed:
  forwarding cannot help, the value only exists at WB.
* **Why are CSR instructions not serializing, then?** They only touch the
  register file through `rs1` and `rd`, like an `add`, so forwarding
  handles those. The CSR itself (`fcsr`) is read and written only in EX,
  in program order, so each one sees exactly what every older instruction
  did to it. A fault in an older instruction restores `fcsr`
  (`rollback_fcsr()`).
* **What does a misprediction cost?** By default 2 cycles: the branch
  resolves in EX, IF only learns the target at the clock edge, so the
  instructions in ID and IF are both wrong and squashed, and the target is
  fetched next cycle. With `--pipeline`, `--pipeline-forward` or
  `--mispredict-penalty 1`, 1 cycle: IF fetches the right one in that same
  cycle and only ID's instruction is lost.
* **Why does `cycles = retired + stalls + flushes + 4` hold?** Each cycle
  is either a commit, a bubble from a stall or a redirect (`flushes` =
  penalty x redirects), or part of the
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
