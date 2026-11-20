# Demo script (about 10 minutes)

A ten-minute demonstration of the simulator, in nine steps: the build,
the course's own evaluator on its sample, the single-cycle model against
the pipeline, the three hazard units on one program (including the
deliberately wrong `none`), the four branch predictors, a floating-point
program, `--trace` on a load-use stall and on a mispredicted branch, the
debugger, and the test suite. Each step gives the commands to type, what
the output shows (every output below was produced by these exact
commands), and one or two sentences to say. A list of likely questions,
with short answers and where to find the details, follows.

## Where the code is

* Notes: `01-simulator-basics.md` (the given machine), `02-pipeline.md`
  (stages, latches, faults, counters), `03-hazards-forwarding.md`,
  `04-branch-prediction.md`, all in `docs/notes/`.
* Code: `pipeline/pipeline.c` (`pipeline_step()` and the five stages),
  `pipeline/control.c`, `pipeline/hazard_stall.c`,
  `pipeline/hazard_forward.c`, `pipeline/bp_static.c`,
  `pipeline/bp_dynamic.c`, `isa/rv32m.c`, `isa/rv32f.c`, `isa/zicsr.c`.

Run everything from the root of the git repository (an unzipped
submission has no `tests/evaluator/`: use the student package's
`sample.s` there), in a terminal at least 100 columns wide. `make check`
takes under half a minute: start it in a second terminal before the demo,
or show its output at the end.

## 1. Build (30 s)

```bash
make clean && make
```

`make clean` prints one `rm` line; `make` prints 23 `gcc` lines (22
source files, then the link) and nothing else: no warnings, with
`-Wall -Wextra`.

Say: "The course's skeleton gave the CPU state, memory, assembler,
decoder, UI and the frame of the pipeline. We wrote the five pipeline
stages, the control signals, the two hazard units, three of the
predictors and the M, F and CSR instructions."

## 2. The evaluator's sample (1 min 30 s)

```
$ ./rvsim tests/evaluator/sample.s --batch | tail -15
fcsr =0x00000011  (frm=0  flags: NV NX)
pc = 0x000000c8
status = ECALL_EXIT   cycles = 85
pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
retired         = 69
CPI             = 1.232
stalls          = 6
forwards        = 50
branches        = 5
mispredicts     = 2
accuracy        = 60.0%
jal             = 1
jalr            = 1
redirects       = 3
squashed        = 6
$ python3 tests/evaluator/evaluate.py . tests/evaluator/sample.s tests/evaluator/sample.txt --verbose
running: rvsim sample.s --batch --hazard forward --predictor 2bit
graded registers: x1..x31, pc, f0..f31, fcsr (65 values)
register state match= 100% ,counter match = 100%
```

(Without `tail`, the run first prints `121`, the sum the program
computes, and the full register dump.)

Say: "This is the course's own sample: hazards, a loop, a call, M and F
instructions. The evaluator copies our tree, puts its reference `ui/` in,
builds it and compares all 65 registers and the nine graded counters
with the reference simulator's output: everything matches."

## 3. Single-cycle against pipeline (1 min)

```
$ ./rvsim tests/evaluator/sample.s --batch --single-cycle | tail -2
pc = 0x000000c8
status = ECALL_EXIT   cycles = 69
```

Say: "The single-cycle machine runs one instruction per cycle: 69
instructions, 69 cycles, and exactly the same final state (same `pc`,
same registers). The pipeline needs 85 = 69 retired + 4 to fill the
pipeline + 6 stalls + 2 x 3 redirects; that sum holds for every run that
reaches its exit." (Note 02, section 11.)

## 4. The three hazard units on one program (1 min 30 s)

`tests/reference/lab3_hazards/h3_kernel.s` is the course's bubble sort
with no `nop` padding; it should print `1939` (1, 9 and 39).

```
$ ./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --hazard none | grep -E '^[0-9]|^status|^stalls|^forwards'
[warning] unhandled ecall a7=0 at pc=0x00000080 (ignored)
510791113
status = ILLEGAL_INSTRUCTION   cycles = 86
stalls          = 0
forwards        = 0
$ ./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --hazard stall | grep -E '^[0-9]|^status|^stalls|^forwards'
1939
status = ECALL_EXIT   cycles = 698
stalls          = 331
forwards        = 0
$ ./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --hazard forward | grep -E '^[0-9]|^status|^stalls|^forwards'
1939
status = ECALL_EXIT   cycles = 403
stalls          = 36
forwards        = 224
```

Say: "`none` deliberately has no hazard unit, so instructions read stale
registers: the sort is wrong and even the exit `ecall` reads an old `a7`,
prints instead of exiting and runs into the data. `stall` waits for each
producer to write back (698 cycles), `forward` takes values from the
latches and only waits after a load (403 cycles; single-cycle: 321)."

## 5. The four predictors (1 min 30 s)

```
$ for p in not-taken btfn 1bit 2bit; do echo "== $p"; ./rvsim tests/reference/lab4_branch/b1_patterns.s --batch --predictor $p | grep -E '^(status|mispredicts|accuracy)'; done
== not-taken
status = ECALL_EXIT   cycles = 1856
mispredicts     = 261
accuracy        = 20.4%
== btfn
status = ECALL_EXIT   cycles = 1432
mispredicts     = 49
accuracy        = 85.1%
== 1bit
status = ECALL_EXIT   cycles = 1506
mispredicts     = 86
accuracy        = 73.8%
== 2bit
status = ECALL_EXIT   cycles = 1476
mispredicts     = 71
accuracy        = 78.4%
```

Say: "Every mispredict costs exactly 2 cycles: 1330 instructions + 4 +
2 x mispredicts gives each cycle count. `btfn` wins here because most of
these branches close short loops, which it predicts right from the first
iteration, while the dynamic predictors first have to warm up." (Note
04, section 8.3.)

## 6. A floating-point program (1 min)

```
$ ./rvsim tests/reference/lab5_fp/f3_kernel.s --batch | grep -E '^[0-9]|^fcsr|^status|^stalls'
1432536311
fcsr =0x00000001  (frm=0  flags: NX)
status = ECALL_EXIT   cycles = 222
stalls          = 9
$ ./rvsim tests/reference/lab5_fp/f3_kernel.s --batch --hazard stall | grep -E '^status|^stalls'
status = ECALL_EXIT   cycles = 449
stalls          = 236
```

Say: "A matrix-vector product with `fmadd.s`, a vector length with
`fsqrt.s` and a polynomial, printing 14, 32, 53, 63 and 11; `fcsr` shows
NX, the inexact flag, from the square root of 4029 and its conversions
to integers. The f registers go through the same hazard unit as the x
registers, so forwarding halves the run: 449 cycles down to 222."

## 7. `--trace`: a load-use stall and a mispredicted branch (1 min 30 s)

```
$ ./rvsim tests/programs/timing/load_use.s --batch --trace | head -9
assembled 'tests/programs/timing/load_use.s' ok. entry point = 0x00000000
[cycle     1] IF 0x00000000 | ID ---------- | EX ---------- | MEM ---------- | WB ----------
[cycle     2] IF 0x00000004 | ID 0x00000000 | EX ---------- | MEM ---------- | WB ----------
[cycle     3] IF 0x00000008 | ID 0x00000004 | EX 0x00000000 | MEM ---------- | WB ----------
[cycle     4] IF 0x0000000c | ID 0x00000008 | EX 0x00000004 | MEM 0x00000000 | WB ----------
[cycle     5] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000004 | WB 0x00000000
[cycle     6] IF 0x00000010 | ID 0x0000000c | EX ---------- | MEM 0x00000008 | WB 0x00000004
[cycle     7] IF 0x00000014 | ID 0x00000010 | EX 0x0000000c | MEM ---------- | WB 0x00000008
[cycle     8] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB ----------
```

Say: "One line per cycle. In cycle 5 the `lw` (0x8) is in EX and the
`addi` that uses its result (0xc) in ID; the value only exists at the
end of MEM, so in cycle 6 the `addi` stays in ID and a bubble goes into
EX, and in cycle 7 it takes the loaded value from MEM/WB."

```
$ ./rvsim tests/programs/timing/branch_mispredict.s --batch --trace | head -9
assembled 'tests/programs/timing/branch_mispredict.s' ok. entry point = 0x00000000
[cycle     1] IF 0x00000000 | ID ---------- | EX ---------- | MEM ---------- | WB ----------
[cycle     2] IF 0x00000004 | ID 0x00000000 | EX ---------- | MEM ---------- | WB ----------
[cycle     3] IF 0x00000008 | ID 0x00000004 | EX 0x00000000 | MEM ---------- | WB ----------
[cycle     4] IF 0x0000000c | ID 0x00000008 | EX 0x00000004 | MEM 0x00000000 | WB ----------
[cycle     5] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000004 | WB 0x00000000
[cycle     6] IF 0x00000014 | ID 0x00000010 | EX 0x0000000c | MEM 0x00000008 | WB 0x00000004
[cycle     7] IF 0x00000018 | ID ---------- | EX ---------- | MEM 0x0000000c | WB 0x00000008
[cycle     8] IF 0x0000001c | ID 0x00000018 | EX ---------- | MEM ---------- | WB 0x0000000c
```

Say: "The `bne` at 0xc is taken but predicted not taken. In cycle 6 it
finds out in EX, the two instructions behind it (0x10 in ID, 0x14 in IF)
are squashed, and cycle 7 fetches the target 0x18: 2 cycles lost."

## 8. The debugger (1 min)

```bash
./rvsim tests/programs/timing/loop_predictors.s
```

Then type `break 0xc`, `run`, `pipe`, `regs`, `step`, `stats`, `quit`.
After `run` and `pipe`:

```
(sim) hit breakpoint at 0x0000000c
status = RUNNING   cycles = 3
(sim) [cycle     4] IF 0x0000000c | ID 0x00000008 | EX 0x00000004 | MEM 0x00000000 | WB ----------
```

Say: "A step is one clock cycle. In the pipeline a breakpoint fires when
IF is about to fetch that address; the instructions ahead of it are
still in flight, so `regs` shows the registers as of the last retired
instruction (only `fcsr` can be ahead: it is written in EX): here `t0` is
still 0, because the `addi t0, x0, 3` at 0x0 reaches WB only in cycle
5." (Note 01, section 13.)

## 9. The test suite (30 s)

```bash
make check
```

It prints (the time on the floating-point line varies from run to run):

```
python3 tests/run_tests.py
121/121 programs passed under 13 configurations each
python3 tests/check_fp.py
single-cycle             760000 results, 0 wrong
pipeline, forwarding     190000 results, 0 wrong
pipeline, stalling       190000 results, 0 wrong
1140000/1140000 floating-point results match exact arithmetic (24 instructions, seed 1, 2.5 s)
python3 tests/check_reference.py
50/50 reference runs match the course's sample tests
python3 tests/check_evaluator.py
24/24 runs get full marks from the course's evaluator
```

(The counts grow as tests are added.)

Say: "Every test program under the single-cycle model and all 12 hazard
unit and predictor combinations, with the timing programs' counters
worked out by hand; every FP instruction under every rounding mode
against exact arithmetic; and the course's own sample tests and
evaluator, all passing."

## Likely questions

**Why are the stages evaluated in reverse order?** So that each stage
reads its input latch before the stage behind it overwrites it, like
pipeline registers that all load on one clock edge. Note 02, section 3;
`pipeline_step()`.

**Why the snapshot `cur`?** The hazard unit and the forwarding muxes
need the latches as they were at the start of the cycle; by the time EX
runs, MEM has replaced MEM/WB and EX has cleared EX/MEM. Note 02,
section 3; `forward_mux()`.

**Why does the stall unit wait 2 cycles for the next instruction, not
3?** WB writes the register file before ID reads it in the same cycle
(`stage_wb()` runs before `stage_id()`), so the consumer can read in the
producer's WB cycle. Note 03, section 5; `decide_stall()`.

**Why can't forwarding remove the load-use stall?** The loaded value
exists only at the end of the load's MEM, which is the same cycle the
next instruction is in EX and needs it. Note 03, section 6;
`decide_forward()`.

**If two instructions in flight write the same register, which value is
forwarded?** The one in MEM: it is the younger. `forward_source()`
checks MEM before WB; `tests/programs/hazards/write_order.s` tests it.

**Why does an `ecall` stall or forward?** It reads a7 and a0, so
`control_from_instr()` declares them as its sources. That is also what
puts them into the scratch state its handler runs on. Note 03, section
3; note 02, section 5.

**How do the f registers use the same hazard logic?** Unified register
numbers: x1-x31 are 1-31 and f0-f31 are 32-63, from the instruction's
`IF_*_FP` flags; the comparisons do not care which file it is. Note 03,
section 3; `control_from_instr()`.

**How do you run single-cycle handlers in a pipeline?**
`run_handler()` gives the handler a scratch `CPUState` holding only the
instruction's operands (forwarded or read in ID), `pc` and `fcsr`, then
reads the result, the next pc and the new `fcsr` back out. Note 02,
section 5.

**Why don't loads and stores use their handlers?** The handler would
access memory in EX. The access belongs in MEM, which is what makes the
load-use hazard and MEM faults happen where they do. Note 02, section 5;
`stage_mem()`.

**Is `fcsr` a hazard?** No: it is read and written only in EX, in
program order, and nothing younger reaches EX after a fault. Note 02,
section 5.

**Why is a mispredict 2 cycles?** The branch is resolved in EX; by then
the two instructions behind it are in ID and IF and are squashed, and
the target is fetched in the next cycle. Note 04, section 2;
`stage_ex()`, `stage_id()`, `stage_if()`.

**Why is `jal` free but `jalr` not?** IF pre-decodes `jal` and fetches
its target at once (`predict_next()`); a `jalr`'s target is in a
register, known only in EX, so it costs 2 cycles unless the target is
pc + 4. Note 04, section 3.

**Why is `squashed` always twice `redirects`?** Every redirect discards
exactly the instruction in ID and the one IF is fetching. Note 02,
section 11.

**Why is a stall not counted in a cycle with a redirect?** The
instruction it would hold is on the wrong path and is squashed anyway.
Note 03, section 7; `tests/programs/timing/stall_in_redirect_cycle.s`.

**What happens if a wrong-path instruction is illegal or fetched outside
memory?** Nothing: faults are carried in the latches and raised only in
WB, and wrong-path instructions are squashed before EX. Note 02,
section 7.

**A load faults while an FP divide by zero is in EX behind it. Is DZ
set?** No: `pipeline_step()` evaluates MEM first and does not run EX
after a MEM fault. `tests/programs/faults/load_fault_fcsr.s` and
`tests/programs/faults/precise_load_fault.s`.

**What does `pc` show at the end?** The exit `ecall` or the faulting
instruction, as in the single-cycle model; at the cycle limit, the
address IF fetches next. Note 02, section 9.

**When is the predictor updated, and when is it read?** Updated in EX,
read in IF; EX runs first in a cycle, so a prediction in the same cycle
already sees the update. For these predictors that changes a count only
in a contrived case (a branch whose target is pc + 4). Note 04, section 6.

**How does the 2-bit counter work, and why start at 1?** 0-3, predict
taken at 2 or more, one step towards each outcome, saturating at 0 and
3. It starts at 1 (weakly not taken) because the course's base says so
(the given `reset_2bit()` sets `CTR_WEAK_NOT_TAKEN`, as Lab Sheet 4
does), and the graded counters must match the reference. The effect: one
mispredict for an always-taken branch, none for a never-taken one. Note
04, section 5; `update_2bit()`.

**Why does `cycles = retired + 4 + stalls + 2 x redirects` hold?** The
first instruction reaches WB in cycle 5, so 4 cycles pass before anything
retires. After that WB retires one instruction per cycle unless it holds
a bubble, and every bubble comes from a stall (one per stalled cycle) or
a redirect (its two squashed instructions). The exit `ecall` retires in
the last cycle. A run that ends in a fault takes one cycle more, the
faulting instruction's own in WB. Note 02, section 11.

**What is aliasing?** The table has 64 entries indexed by pc[7:2], so
branches 256 bytes apart share one; `tests/programs/timing/predictor_aliasing.s`
shows it costing a mispredict. Note 04, sections 4 and 8.2.

**Why does `forwards` change with the predictor?** A mispredict's two
bubbles push a producer out of the pipeline, and the consumer then reads
the register file. Note 04, section 8.3. (`forwards` is not graded.)

**`none` gives wrong answers. How do you know they are the same wrong
answers as the reference simulator's?** The course's lab 3 sample tests
include `--hazard none` runs with the reference's (wrong) output.
`python3 tests/check_reference.py` builds a copy of the simulator with
`jal` resolved in EX instead of IF and runs it with `--predictor
not-taken`, the two differences of that earlier design: all three `none` runs
match in full (registers, `pc`, status, message, printed output,
counters). The default build prints `510791113` for `h3_kernel` under
`none` rather than the golden's `510791112` because its timing differs
(prediction, `jal` in IF), so different stale values are read.

**How do you know the counters are right?** The comments of the
programs in `tests/programs/timing/` derive each counter by hand and
`tests/run_tests.py` compares; `tests/check_reference.py` compares the
course's sample tests with the reference simulator's output; and
`tests/run_tests.py` checks the identities
`cycles = retired + 4 + stalls + 2 x redirects` and
`squashed = 2 x redirects` on every pipeline run of every test program
(`counter_problems()` in `tests/simlib.py`).

**What if a program has no exit?** Execution runs into the zero-filled
memory after it, and 0x00000000 is not an instruction:
`ILLEGAL_INSTRUCTION` (`tests/programs/faults/falls_off_end.s`). Note 01,
section 5.

**Why is `li` always two instructions, and why add 0x800?** Pass 1 must
know every line's size before labels are known, so `li` is always
`lui` + `addi`; `addi` sign-extends its 12 bits, so the upper part is
rounded (+0x800) to make up for a negative low part. Note 01, section 9;
`li_split()`.

**Why is x0 "no register" in the hazard logic?** It never carries a
value, so it must never cause a stall or be forwarded (a `lw x0` would
otherwise forward the loaded word). Note 03, section 3; `reg_or_none()`.

**How would you add another hazard unit or predictor?** Write a
`HazardDetector` (or `BranchPredictor`) and add it to the table in
`pipeline/hazard.c` (or `pipeline/branch_predictor.c`); `--hazard` and
`--predictor` find it by name. Nothing in the pipeline changes. The new
file also needs its `extern` in `hazard.h` (or `branch_predictor.h`), a
line in the `Makefile`'s `SRCS`, and its name in the `hazard_names()` (or
`bp_names()`) string that the usage message prints.
