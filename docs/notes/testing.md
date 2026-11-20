# Testing: what each check proves, and what it cannot

The simulator is checked from five directions. Hand-written programs in
`tests/programs/` state their expected results in comments, and
`tests/run_tests.py` runs each one under the single-cycle model and all 12
pipeline configurations, which must agree with each other and with the
comments. `tests/check_fp.py` compares every floating-point instruction
with exact arithmetic. `tests/check_reference.py` and
`tests/check_evaluator.py` compare the simulator with the course's own
sample tests and grade it with the course's own evaluator. `tests/fuzz.py`
runs random programs on which every model must agree, and
`tests/check_rars.py` checks the hand-written expectations themselves in
RARS. This note describes each script, the annotation format, how expected
values are worked out, the counter identities every run must satisfy, the
program groups, how to add a test and how to debug a failure.

## 1. The scripts at a glance

`make check` runs the first four; each prints one summary line and exits
with an error if anything fails. The scripts need Python 3.10 or newer and
no packages. The final lines below are from runs of the current code (the
time in `check_fp.py`'s line varies from run to run).

| script | checks | final line |
|---|---|---|
| `tests/run_tests.py` | every program in `tests/programs/`, 13 configurations | `121/121 programs passed under 13 configurations each` |
| `tests/check_fp.py` | 24 F instructions, 5 rounding modes, static and dynamic, against exact arithmetic | `1140000/1140000 floating-point results match exact arithmetic (24 instructions, seed 1, 2.6 s)` |
| `tests/check_reference.py` | the course's sample tests, every golden in full | `50/50 reference runs match the course's sample tests` |
| `tests/check_evaluator.py` | the course's evaluator: build, grading of every gradable run | `24/24 runs get full marks from the course's evaluator` |
| `tests/fuzz.py` (`make fuzz`) | random programs, 13 configurations | `500/500 random programs agree in all 13 configurations (seed 1)` |
| `tests/check_rars.py` | the programs' expectations, in RARS 1.6 | `88 programs hold in RARS, 0 do not, 33 cannot run there (@rars no)` |

`tests/simlib.py` (running `./rvsim` the way the evaluator does and
parsing its dump) and `tests/annotations.py` (reading a program's
expectations) are shared by the scripts.

## 2. How a program states what it must compute

`tests/annotations.py` reads comments of this form, anywhere in a program:

| annotation | meaning |
|---|---|
| `# @expect a0=55 t1=0x37 s2=-1` | integer registers at the end: ABI names, `xN` or `fp`; values in decimal (negative allowed) or hex, as 32-bit patterns |
| `# @expect-freg fa0=1.5 ft1=0x7fc00000` | f registers: raw bits in hex, or a float literal (`nan` means the canonical NaN) |
| `# @expect-fflags 0x11` | the exception flags, fcsr bits 4..0 |
| `# @expect-status MEM_FAULT` | the final status; `ECALL_EXIT` when absent |
| `# @expect-output "55"` | what the program prints (C escapes; several lines are concatenated) |
| `# @expect-counters forward/2bit cycles=85 stalls=6` | counters of the configurations whose name matches the pattern |
| `# @args --max-cycles 200` | extra options for every run |
| `# @rars no` | RARS cannot run this program the same way; `check_rars.py` skips it |

Configuration names are `single-cycle` and `<hazard>/<predictor>`, for
example `stall/btfn`; a pattern may use `*`: `forward/*`, `*/2bit`, `*/*`.
The counters that can be pinned are `cycles`, `retired`, `stalls`,
`forwards`, `branches`, `mispredicts`, `jal`, `jalr`, `redirects` and
`squashed`. A malformed annotation, an unknown one, an unknown counter or a
pattern that matches no configuration makes the program fail (with the
file and line of the annotation, where it is malformed), so a typing error
cannot silently switch a check off.

### Where the expected values come from

From the program, never from the simulator's output. Registers are worked
out by hand (the program's header explains why each value is what it is),
or taken from the course's handout and lab sheets (`handout/`,
`labsheets/`). Every counter of every program in `timing/` is derived by
hand in its header, cycle by cycle where needed; for example
`tests/programs/timing/load_use.s`:

```
#   lui  t0            (la is lui + addi)
#   addi t0, t0, lo    t0 from EX/MEM
#   lw   t1, 0(t0)     t0 from EX/MEM
#   addi t2, t1, 1     1 stall, then t1 from MEM/WB
#
# forward: 1 stall, 3 forwarded operands: 8 + 4 + 1 = 13 cycles.
# stall:   each of the three consumers follows its producer directly and
#          waits 2 cycles: 6 stalls, 8 + 4 + 6 = 18 cycles.
#
# @expect t1=41 t2=42
# @expect-counters forward/* cycles=13 retired=8 stalls=1 forwards=3
# @expect-counters stall/*   cycles=18 retired=8 stalls=6 forwards=0
# @expect-counters none/*    cycles=12 retired=8 stalls=0 forwards=0
```

`check_rars.py` then checks the register, flag and output expectations of
every program that RARS can run in an independent simulator.

## 3. `tests/run_tests.py`

Every program runs 13 times: `--single-cycle`, and each of the 3 hazard
units x 4 predictors (`simlib.configurations()`). For each run:

* **Models that handle hazards** (single-cycle, `stall/*`, `forward/*`)
  must end as the annotations say: status, registers, f registers, fflags,
  output.
* **The pipeline must equal the single-cycle model** in everything else
  too: all 32 x registers, all 32 f registers, fcsr, pc, status and output
  (`difference()`); and a program that exits must retire exactly as many
  instructions as the single-cycle model executed (its `cycles`).
* **Every pipeline run's counters must add up** (`simlib.counter_problems()`,
  section 4), and equal every value pinned with `@expect-counters`.
* **Without a hazard unit** (`none/*`) results are wrong on purpose, so only
  the counters are checked; the run must still end in a dump (no crash, no
  timeout).

A program that does not assemble fails once and is not run further. Runs
go in parallel threads, so the 1,573 runs of the 121 programs take about 5
seconds. Arguments: files or folders to run (default: all of
`tests/programs/`), `-v` to name every program, `--quick` for 4
configurations instead of 13.

What it proves: for these programs, the pipeline computes what the
single-cycle model computes under every hazard unit and predictor that
handles hazards, both agree with values worked out independently, and the
timing of the pipeline is what the hand derivations in `timing/`,
`labsheets/`, `handout/` and `hazards/cycle_budget.s` say. What it cannot
prove: anything about programs it does not run, and a counter that no
program pins (most programs pin none; they rely on the identities in
section 4 and on agreement with the single-cycle model).

## 4. The counter identities

`simlib.counter_problems()` checks these on every pipeline run, whatever
the program (they are in `tests/README.md` too):

```
squashed = 2 x redirects
mispredicts <= redirects <= mispredicts + jalr
mispredicts <= branches
cycles = retired + 4 + stalls + 2 x redirects      (for a run that exits)
cycles = retired + 5 + stalls + 2 x redirects      (for a run that faults)
```

Why each holds, from `pipeline/pipeline.c`:

* **squashed = 2 x redirects.** A redirect is decided in EX
  (`next_pc != d->pred_next` in `stage_ex()`). In that cycle `stage_id()`
  discards the instruction in IF/ID and `stage_if()` the word it would have
  fetched, and each counts one in `stats.squashed`. The IF/ID latch always
  holds an instruction then: the redirecting instruction was in ID the
  cycle before, and in that cycle IF fetched (no stall, or it would not
  have moved on; no redirect or stop, or it would have been squashed).
* **mispredicts <= redirects <= mispredicts + jalr.** Only a branch or a
  `jalr` can produce a next pc that IF did not fetch: IF reads a `jal`'s
  target from the instruction itself, and every other instruction
  continues at pc + 4, which is what IF fetched. A mispredicted branch is
  always a redirect; a `jalr` is one unless its target happens to be pc +
  4 (`tests/programs/timing/jalr_to_next.s`).
* **cycles = retired + 4 + stalls + 2 x redirects.** Each cycle, WB either
  retires an instruction or holds a bubble. The first instruction reaches
  WB in cycle 5, so there are 4 cycles before any retirement; after that,
  every bubble comes from a stall (one bubble into EX per stalled cycle) or
  a redirect (two squashed instructions). The last cycle is the one in
  which the exit `ecall` retires.
* **cycles = retired + 5 + stalls + 2 x redirects** for a run that ends
  in a fault. The same count, plus the cycle the faulting instruction
  spends in WB, where it is raised instead of retiring. When it was
  added it held on all 5,680 faulting pipeline runs among the test
  programs and 1,500 random programs, under the 12 configurations. When
  `--max-cycles` stops a run, instructions are still in flight, so no
  identity is checked then.

## 5. The program groups

`tests/programs/` holds 121 programs (`tests/programs/README.md` lists
the groups too):

| group | programs | what they cover |
|---|---|---|
| `basic/` | 7 | the RV32I ALU instructions, `lui`/`auipc`, writes to x0, the two system calls |
| `memory/` | 8 | loads of every width with sign or zero extension, stores, misaligned accesses, data directives, arrays, a stack frame |
| `control/` | 13 | every branch (signed, unsigned, against zero, operands swapped), jumps, calls, recursion, loop shapes, three predictor workloads |
| `rv32m/` | 3 | the products and quotients, including x / 0 and INT_MIN / -1 |
| `fp/` | 22 | every F instruction: arithmetic, fused, min/max, sign injection, comparisons, classification, conversions, static and dynamic rounding, flags, special values, subnormals, tininess after rounding |
| `csr/` | 4 | the Zicsr instructions on fflags, frm and fcsr, by name and by number, and their aliases |
| `hazards/` | 6 | dependency chains (integer, FP, mixed), load-use, the order of writes to one register, `--max-cycles` |
| `timing/` | 16 | one hazard or control situation each, with every counter of every configuration worked out in the header |
| `faults/` | 13 | illegal instructions, accesses and fetches outside memory, invalid rounding modes, unknown CSRs: the status and a precise state |
| `algorithms/` | 11 | whole programs: sorts, searches, a sieve, GCD, Collatz, string routines, integer and FP matrix products, a dot product, Newton's square root |
| `assembler/` | 6 | what the course's assembler does: labels, `.align`, data before code, `li` with a label, every alias |
| `handout/` | 4 | the sample programs handed out with the labs |
| `labsheets/` | 8 | the programs of lab sheets 4 and 5, rebuilt from the sheets, with the sheets' figures (`labs.md`) |

28 programs pin counters with `@expect-counters` (82 lines in all): every
program in `timing/` and `labsheets/`, three in `handout/` and one in
`hazards/`. A few headers, to show the style:

* `tests/programs/timing/stall_in_redirect_cycle.s`: a stall that would
  hold a wrong-path instruction is not a stall. The stall unit asks for one
  in the very cycle in which a taken branch redirects; the instruction it
  would hold is squashed, so no stall is counted: 9 + 4 + 2 = 15 cycles
  with either unit.
* `tests/programs/timing/ecall_operands.s`: `ecall` reads a7 and a0 like
  any instruction reads its sources, so it forwards and stalls like one:
  with the stall unit 2 stalls for each `ecall` whose a7 is written right
  before it.
* `tests/programs/faults/load_fault_fcsr.s`: a load outside memory with an
  `fdiv.s` by zero and a `csrwi frm, 3` behind it; fcsr must stay 0
  (`05-m-and-f-extensions.md`, section 4.4).
* `tests/programs/fp/underflow_tininess.s`: a product below 2^-126 that
  rounds up to 2^-126 raises NX but not UF.
* `tests/programs/assembler/align_bytes.s`: `.align n` pads to a multiple
  of n bytes, not 2^n.

## 6. `tests/check_fp.py`

Section 2.13 of `05-m-and-f-extensions.md` describes it: an exact model of
every F instruction except `flw` and `fsw`, 5000 vectors per instruction
(directed and seeded random), every rounding mode, static and dynamic,
flags cleared before and read after each operation, on the single-cycle
model and (every fourth vector) on the pipeline with both hazard units.
Options: `-v` (every instruction, every mismatch), `--seed`, `--count`,
`--keep DIR` (keep the generated programs), `--inject N` (self-test:
corrupt N expected values per program; `--count 500 --inject 3` reported
`self-test: 24/24 corrupted expectations were reported`). It proves the
results and flags right on the host where it runs, for those vectors; on
another host it must be run again (`assumptions.md`).

## 7. `tests/check_reference.py` and `tests/check_evaluator.py`

`evaluation.md`, section 6, describes both. In short:
`check_reference.py` compares every golden of the course's sample tests
in full (registers, pc, status, fault message, output, every counter),
building a second copy of the simulator with `jal` resolved in EX for the
pipeline goldens of labs 2 and 3; `check_evaluator.py` requires our `ui/`
to be the reference `ui/`, builds the way `evaluate.py` builds, and grades
every gradable run with `evaluate.py`'s own parser. What they cannot show
is the hidden tests.

## 8. `tests/fuzz.py`

Each program is generated from a seed and an index, so a failure can be
reproduced exactly. The generator mixes integer, M and F instructions,
loads and stores of every width (aligned or not), forward branches,
counted loops (nested once), calls to leaf and non-leaf functions,
indirect jumps through `jalr`, CSR accesses, changes of the rounding mode
and prints; about 4% of the programs may end in a fault on purpose (a
reserved dynamic rounding mode, or a load outside memory). Every program
runs in all 13 configurations with `--max-cycles 200000`:

* the single-cycle run must end before the limit;
* with the stall or the forward unit the pipeline must end in exactly the
  single-cycle state (all registers, fcsr, pc, status, output) and, when
  the program exits, retire as many instructions as the single-cycle model
  executed;
* every pipeline run, `none/*` included, must end in a dump whose counters
  satisfy the identities of section 4.

`make fuzz` runs 500 programs with seed 1 (`make fuzz COUNT=5000 SEED=7`
for more): `500/500 random programs agree in all 13 configurations
(seed 1)`, in under half a minute. A failing program is saved in
`tests/fuzz_failures/`; `python3 tests/fuzz.py --seed 7 --start 31 --count
1 --emit` prints program 31 of seed 7 without running it.

What it proves: across many programs nobody wrote by hand, hazards,
forwarding, stalls, squashes, faults and the predictors never make the
pipeline's architectural state differ from the single-cycle model's. What
it cannot prove: that the single-cycle model is right (both run the same
handlers, so a wrong handler is wrong in every model; that is what the
annotations, `check_fp.py` and the course's goldens are for), anything
about counters beyond their identities, or anything about backward
branches other than counted loops.

## 9. `tests/check_rars.py`

RARS 1.6, the simulator used in the course's labs, is an independent
implementation. The script runs each program in RARS (a step limit of
5,000,000), asks it for the registers that the program's `@expect` and
`@expect-freg` lines name (and fflags), and compares them, the output and
the exit with the expectations. It checks the expectations, not `./rvsim`:
if a hand-derived value were wrong, RARS would disagree.

RARS lays memory out differently (code at 0x00400000, data at 0x10010000),
so expectations never name a register that holds an address, and some
programs cannot run there the same way. Those carry `# @rars no` and a
comment with the reason: the fault programs (RARS reports a fault as its
own runtime exception, not as a status), programs that use `li` with a
label, `//` comments, `.align` in bytes or a stack at 0x10000, misaligned
accesses (RARS traps), and the places where RARS 1.6 departs from the F
specification (listed in `assumptions.md`). The last run: `88 programs
hold in RARS, 0 do not, 33 cannot run there (@rars no)`. Without Java or
the RARS jar (at the default location the script names, or wherever the
`RARS_JAR` environment variable points) it says `skipped` and passes.

## 10. Adding a test

1. Write the program in the course's assembler syntax (`RUNNING.md`, "What
   a program may contain") in the right group of `tests/programs/`.
2. Put a header comment saying what it tests and why the expected values
   are what they are, then the annotations, worked out by hand: never run
   the simulator and copy its output, which would only test that the
   simulator agrees with itself.
3. If it is about timing, derive the counters and pin them with
   `@expect-counters` for the configurations you derived.
4. `python3 tests/run_tests.py tests/programs/<group>/<name>.s` runs it in
   all 13 configurations; `python3 tests/check_rars.py <the same path>`
   checks the expectations in RARS, or mark it `# @rars no` with the
   reason.
5. `make check` before committing.

A test for the course's evaluator is different: a program with a `# RUN:`
line (and `# GRADE: int+fp` for floating point) and an expected `--batch`
output. For your own programs the expected file has to come from
somewhere, and generating it with `./rvsim` only tests the evaluator's
handling (build, options, parsing), not correctness; `RUNNING.md` shows the
commands.

## 11. Debugging a failure

**See what differs.** `run_tests.py` prints every difference per
configuration. With a copy of `load_use.s` whose expectation was changed to
`t2=43` and `stalls=5` for `stall/*`:

```
FAIL <copy>/load_use_wrong.s
       [single-cycle] t2 = 0x0000002a, expected 0x0000002b
       [stall/not-taken] t2 = 0x0000002a, expected 0x0000002b
       [stall/not-taken] stalls = 6, expected 5
       ...
0/1 programs passed under 13 configurations each
```

A difference in every model points at the expectation or at a handler; a
difference in the pipeline only (reported as `differs from single-cycle (in
brackets): ...`) points at the pipeline; a difference in one hazard unit
or one predictor narrows it further.

**Watch the pipeline.** `./rvsim prog.s --batch --trace` prints, before
each cycle, the address each stage holds in that cycle (`----------` is a
bubble). The IF column is the address being fetched. For `load_use.s`:

```
[cycle     4] IF 0x0000000c | ID 0x00000008 | EX 0x00000004 | MEM 0x00000000 | WB ----------
[cycle     5] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000004 | WB 0x00000000
[cycle     6] IF 0x00000010 | ID 0x0000000c | EX ---------- | MEM 0x00000008 | WB 0x00000004
[cycle     7] IF 0x00000014 | ID 0x00000010 | EX 0x0000000c | MEM ---------- | WB 0x00000008
```

In cycle 5 the `lw` at 0x8 is in EX and the `addi` at 0xc, which uses its
result, is in ID: the forward unit stalls, so IF and ID hold. In cycle 6
the `addi` is still in ID, IF is still at 0x10, and a bubble is in EX; in
cycle 7 the `addi` is in EX and takes the loaded value from MEM/WB. A
redirect shows as two bubbles behind the branch and IF at the target; an
exit or fault as IF and ID emptied.

**Step through it.** `./rvsim prog.s` without `--batch` starts the
debugger: `step [n]` (cycles), `run`, `break <addr>`, `clearbreak <addr>`,
`regs`, `pipe`, `stats`, `mem <addr> <len>`, `status`, `help`, `quit`. In
the pipeline the pc the debugger shows, and that breakpoints compare with,
is the address IF fetches next, so a breakpoint stops the machine when
that address is about to be fetched, not when the instruction there
retires:

```
(sim) breakpoint set at 0x00000010
(sim) hit breakpoint at 0x00000010
status = RUNNING   cycles = 4
(sim) [cycle     5] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000004 | WB 0x00000000
```

(`break 0x10`, `run`, `pipe` on `load_use.s`.) Commands can be piped in:
`printf 'break 0x10\nrun\npipe\nquit\n' | ./rvsim prog.s`.

**Floating point.** `python3 tests/check_fp.py -v` lists every mismatch
with its operands, rounding mode, expected and actual result and flags;
`--keep DIR` keeps the generated programs for running by hand.

**Random programs.** A fuzz failure names its seed and index and is saved
in `tests/fuzz_failures/`; run it by hand in the configuration that
failed, for example `./rvsim tests/fuzz_failures/<name>.s --batch --hazard
stall`, compare with `--single-cycle`, and use `--trace` on the cycles
around the first difference.
