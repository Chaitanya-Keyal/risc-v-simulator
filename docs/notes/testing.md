# Testing - how we know the simulator is right

## In short

Six layers. **150 hand-written programs** in `tests/programs/` each state
their expected final state in comments; `run_tests.py` runs each one (plus the
handout samples and lab sheet programs directly in `tests/` and the
five examples in `docs/examples/`) under 22 configurations and requires every
run to match the expectations *and* every other run. **`check_repl.py`** and **`check_cli.py`** cover what a batch run
cannot: debugger breakpoints and command-line details. **`check_reference.py`**
runs the course's sample tests (`tests/reference/`) and requires the
reference implementation's output byte for byte, timing included.
**`check_evaluator.py`** builds the simulator the way the course's
evaluator does (`tests/evaluator/`) and grades every run it can.
**`check_rars.py`** checks the
expectations against RARS, an independent simulator, wherever RARS follows
the RISC-V spec. **`fuzz.py`** generates random programs and compares RARS
with the same 22 configurations. Since the pipeline must end in
exactly the single-cycle model's state, any hazard, forwarding or prediction
bug shows up as a difference.

| Command | What | Time |
|---------|------|------|
| `make check` | every program (the handout samples and lab sheet programs in tests/, tests/programs, docs/examples) x 22 configurations, then `check_repl.py`, `check_cli.py`, `check_reference.py` and `check_evaluator.py`; lab sheet 4's `make test` | about 10 s |
| `python3 tests/run_tests.py -k fp --quick -v` | a subset, 3 configurations | seconds |
| `python3 tests/check_rars.py` | every `@rars yes` program against RARS | about 10 s |
| `make fuzz` | 200 random programs against RARS and all configurations | about 2 min |
| `make test` | the handout's smoke test: `--batch` on every `tests/*.s` | instant |
| `make submission ID1=<id> ID2=<id>` | builds `FA_<ID1>_<ID2>.zip` from the last commit and runs the course's `evaluate.py` on it with the sample | seconds |

## Annotations

Every program in `tests/programs/` starts with a comment saying what it tests,
then annotation lines (parsed by `tests/annotations.py`):

```
# @expect a0=55 t1=0x37 s2=-1          integer registers, decimal or hex
# @expect-freg fa0=1.5 ft1=0x7fc00000  FP registers: bits, or a float literal (nan = canonical)
# @expect-fflags 0x10                  fcsr bits 4:0 at the end
# @expect-status ECALL_EXIT            or ILLEGAL_INSTRUCTION, MEM_FAULT, HALTED, RUNNING
# @expect-output "55\n"                program output, C escapes, lines concatenate
# @expect-error "(line 7): too large"  the assembler must reject it with this message
# @stdin "42\n"                        program input, C escapes, lines concatenate
# @expect-mem 0x40=0x12345678          a word at an address in this simulator's layout
# @rars yes|no                         does the program run identically in RARS (default yes)
# @args --max-cycles 200               extra simulator options (after each configuration's)
# @varies t4 t5                        registers allowed to differ between models
```

Expectations only ever name values that do not depend on the memory layout
(RARS puts code at `0x00400000` and data at `0x10010000`), so `sp`, `ra` and
pointers are never checked in `@rars yes` programs. `@varies` exists for
registers that hold `rdcycle` results, the only legitimate difference between
models.

| Directory | Programs |
|-----------|----------|
| `basic/` | every RV32I ALU instruction, shifts, `lui`/`auipc`, x0 |
| `memory/` | every load/store width, sign/zero extension, little endian, misaligned |
| `control/` | signed and unsigned branches, branch pseudos, loops, `jal`/`jalr`/`call`/`tail` |
| `calls/` | recursion (factorial, Fibonacci), callee-saved registers |
| `rv32m/` | multiply high, divide by zero, overflow |
| `fp/` | arithmetic, rounding modes, NaN/inf/zero rules, conversions, fused ops, flags, subnormals, flags raised behind the exit `ecall` taken back (`flags_after_exit.s`) |
| `csr/` | Zicsr on `fflags`/`frm`/`fcsr`, the FP CSR pseudos, counters, constants defined later as CSR operands |
| `syscalls/` | every print service, exit with a code, the reads on whole lines (with `@stdin`) |
| `hazards/` | RAW chains, load-use, FP chains, long-latency and WAW, int/FP interleaving, a program needing more cycles than instructions (`cycle_budget.s`: `--max-cycles` counts cycles) |
| `branches/` | predictor workloads: nested loops, patterns, correlated branches, early exits |
| `algorithms/` | sorting, matrix multiply (int and float), sieve, gcd, strings, Newton's method |
| `data/` | data directives, `value : count`, `.eqv`, `.equ`/`.set` (forward references, label aliases), labels, expressions, `%hi`/`%lo` |
| `pseudo/` | RARS and GNU pseudo-instructions, both `csrw` orders, operands without commas, absolute addresses, encodings and code sizes |
| `prof_syntax/` | the handout's own style: `li reg, label`, `.align` in bytes, data first, code right after data, the samples |
| `errors/` | illegal words, out-of-range loads/stores, bad rounding modes, `ebreak`, read-only CSRs, precise faults with a slow integer unit, `fcsr` restored after a fault (`fcsr_rollback*.s`) |
| `asm_errors/` | programs the assembler must reject cleanly, each with its message and line |

## `run_tests.py`

For each program, 22 runs:

| Name | Options |
|------|---------|
| `single` | `--model single` |
| `pipe/stall/<bp>`, `pipe/forward/<bp>` | `stall` and `forward` x `not-taken`, `btfn`, `1bit`, `2bit`, `static-nt`, `static-t`, `gshare` (2-cycle mispredicts) |
| `pipe/hp-units` | `forward`, `2bit`, `--latency hp` (Hennessy & Patterson: fpadd 4, mul 7, div 25) |
| `pipe/odd-units` | `forward`, `2bit`, `--latency fpadd=2,mul=3,div=5` |
| `pipe/stall/static-nt/1` | close to lab sheet 2's pipeline: `stall`, `static-nt`, `--mispredict-penalty 1` (but the reference's 2-latch stalling, not `--pipeline`'s 3-latch) |
| `default` | no options: the defaults, `forward` and `2bit` (what a test without options runs) |
| `lab3/forward`, `lab3/stall` | `--lab 3 --hazard forward` or `--lab 3 --hazard stall`: lab 3's pipeline (no prediction) and statistics block |
| `pipe/forward/gshare/1` | `forward`, `gshare`, `--mispredict-penalty 1` |

Every run has `--batch --stats --fregs` in front (so the details, lab
sheet 3's summary line and the f registers are printed). Every option is
independent, so the explicit `--hazard`/`--predictor` runs are exactly
those; only the `lab3/*` runs use `--lab`
([which lab](../../README.md#which-lab-a-command-runs)).

Each run is parsed from the batch output (`parse_output()`: program output,
registers, FP registers, `fcsr`, `pc`, status and fault message, `retired`,
memory dumps) and then:

1. checked against the annotations (`check_expectations()`);
2. compared with the first run on everything in `RunResult.state()`. All
   integer and FP registers (except `@varies`), `fcsr`, `pc`, status, fault
   message, output, retired-instruction count and dumped memory must be
   identical. Cycle counts are not compared;
3. for a pipeline run that ends normally, checked against the lab sheets'
   identity `cycles = retired + stalls + flushes + 4`, where `flushes` is
   the cycles lost to redirects, 2 or 1 per redirect
   (`check_cycle_identity()`).

The two multi-cycle configurations matter: by default every unit takes 1
cycle (lab sheet 5), so instructions finish in order and the structural,
WAW and precise checks never fire. `hp-units` and `odd-units` change which
instructions overlap, so a forwarding, WAW or `fcsr` bug that the default
latencies hide shows up there. A program's `@args` come after each
configuration's own options, so `@args --latency int=10` gives every
pipeline run a slow integer unit on top of its other latencies, and `@args
--latency hp` gives every pipeline run H&P's units (the two examples about
multi-cycle units, `waw_structural.s` and `precise_fault.s`, do this).

A program with `@expect-error` must be rejected by the assembler in every run,
at once, with an `assembly error` containing the text (line number included);
a crash, a hang or a successful assembly fails it.

## `check_repl.py` and `check_cli.py`

`check_repl.py` pipes debugger commands into each of the 21 pipeline
configurations (14 sessions):
breakpoints, then `run`, `regs`, `fregs`, `stats` and `mem` until the program
ends, and requires the output of every command to equal the single-cycle
model's (cycle counts aside). Its programs are the scenarios in `tests/repl/`
(a divide overtaken by younger instructions, a store at the breakpoint, FP
units, a loop hitting its breakpoint again and again, `step` before `run`) and
a breakpoint at every instruction of several test programs.

`check_cli.py` runs the lab sheets' commands (7 checks). Lab sheets 2 and 3:
`--batch --single-cycle` is the reference, `--pipeline` and
`--pipeline-forward` must run to the end without input and match its
register lines, and the summary line of `micro.s`, `sample1`, `sample2`,
`sample4` and the ideal-pipeline example must be exactly the sheets'
reference figures, in both modes. Lab sheet 4 (`check_lab_sheet_4`): `--lab
4` must be the `forward`/`2bit` pipeline (the defaults), and for
`t1_counted_loop.s` .. `t4_calls.s` every one of `not-taken`, `btfn`,
`1bit`, `2bit` must leave the oracle's registers and give the sheet's
cycles, branches, mispredicts, `jal`, `jalr` and redirects (and `static-nt`
lab sheet 2's column of cycles). Lab sheet 5 (`check_lab_sheet_5`): its four
programs, rebuilt from the sheet, must keep the `2bit` predictor under
`--hazard forward` and `--hazard stall` and leave the oracle's registers and
`fcsr` (`--fregs`); their timing is no longer pinned to the sheet's table,
since the reference implementation's goldens are the timing authority and
give different figures (05-floating-point.md). It also checks the CPI in
both models (cycles / instructions, also after a fault), any number of
`--dump-mem` ranges, that a bad option (a misspelt `--hazard` or
`--predictor` name, the words of a comment on a `# RUN:` line) is only a
warning on stderr and the run goes on, and (`check_max_cycles`) that `--max-cycles 242` stops
`tests/cli/endless_loop.s` after exactly 242 clock cycles in either model,
with `status = RUNNING` and the reference's `-> stopped: reached max cycle
limit (242)` line. That program is not in `tests/programs/`: the models stop
in different places, since a cycle is one instruction only in the
single-cycle model.

## `check_reference.py`

`tests/reference/` is the course's sample test suite as handed out: three
programs per lab (`broad`, `edge`, `kernel`), each with the command lines it
runs (`# RUN: name options`) and, for labs 2-5, the reference
implementation's complete output for every run in `expected/` (41 goldens).
`check_reference.py` runs each from a scratch directory (as
`tests/<program>.s`, the path the goldens were made with) and requires
exactly the golden, byte for byte: registers, `fcsr` line, status, cycles
and every statistic, `forwards` included. Each lab's reference was its own
program, and labs 2 and 3 gave the same options other meanings (no hazard
handling, no predictor), so their runs add `--lab 2` or `--lab 3`. Labs 4
and 5 are the finished simulator: their runs must match as given and with
`--lab N` too. The lab 5 goldens come from an older ui/ that printed the f
registers before `pc`; the reference ui/ prints none, so they are compared
without that block, and the block itself against `--fregs`. The lab 1
programs have no goldens: `--lab 1` must print exactly what
`--single-cycle` prints, with the course's oracle cycles and output. That
is 6 + 12 + 2 x 15 + 2 x 8 + 3 = 67 runs. Three goldens record wrong results on
purpose (`h1`-`h3` under `--hazard none`); the simulator gives the same
wrong results.

```
$ python3 tests/check_reference.py
67/67 reference runs matched the course's goldens
```

```
$ python3 tests/run_tests.py -k branches --quick -v
PASS tests/sample2_mem_and_branches.s
PASS tests/programs/branches/early_exit.s
...
7/7 programs passed under 3 configurations each
```

## `check_evaluator.py`

`tests/evaluator/` is the course's student package as handed out:
`evaluate.py` (the script of the final evaluation), `ref_ui/` (the
reference `ui/` it puts in place of ours before building) and a sample
test. `evaluate.py` runs `./rvsim prog.s --batch <options from the # RUN:
line>` (stdin closed, 10 s limit) and scores `x1`-`x31` and `pc`
("register state match") and the counters `cycles`, `retired`, `stalls`,
`branches`, `mispredicts`, `jal`, `jalr`, `redirects`, `squashed`
("counter match"; with `--single-cycle` only `cycles`). The check:

1. requires `ui/` to be byte for byte `ref_ui/`, so our build is the
   evaluator's build;
2. builds the repository with `evaluate.py`'s own `prepare_and_build()` (a
   clean copy, `ref_ui/` swapped in, plain `make`);
3. runs the sample and every sample-test run with a golden (labs 2 and 3
   with `--lab N`) the way `evaluate.py` runs one, and grades it with its
   own `parse_dump()`: every register, every counter and the status must
   match;
4. runs `evaluate.py` itself, end to end, on the sample.

```
$ python3 tests/check_evaluator.py
42/42 runs got full marks from the course's evaluator
```

`make submission ID1=<id> ID2=<id>` builds `FA_<ID1>_<ID2>.zip` the way
the course asks for it (one folder `FA_<ID1>_<ID2>/` with the Makefile at
its top) from `git archive HEAD`, so only committed files go in, without
`tests/evaluator/`, and then runs `evaluate.py` on it with the sample.
In the zip, `check_evaluator.py` skips.

## `check_rars.py`

Runs each `@rars yes` program in RARS (`java -jar rars1_6.jar nc me sm ...`)
and compares the registers named in `@expect`/`@expect-freg`, `fflags`, the
output and the status. It makes the expectations trustworthy without trusting
this simulator. A program's `--max-cycles` (from `@args`) becomes RARS's step
limit (RARS counts instructions, this simulator cycles; the one program
with a limit, `cycle_budget.s`, finishes well within it), and `@stdin` is
fed to RARS too. `@rars no` programs are skipped: they
use this simulator's own features (the handout syntax, misaligned access,
faults, assembly errors) or cover a case where
RARS 1.6 breaks the spec (the table in 05-floating-point.md). Set `RARS_JAR`
if the jar is not at `~/opt/rars/rars1_6.jar`; without Java it skips.

## `fuzz.py`

Each program comes from a seed and an index, so any failure can be rerun
exactly. The generator writes:

* a data buffer of random words and special FP bit patterns (NaNs, infinities,
  zeros, subnormals, large values);
* about 100 random items: ALU and M instructions, aligned loads and stores
  into the buffer, FP arithmetic and conversions with random rounding modes,
  CSR accesses, forward branches and small (nested) loops. Sources are
  biased towards recent destinations, so dependences (and hazards) are
  frequent;
* an epilogue that reads `fcsr`, folds the buffer into a checksum register
  and exits.

It runs RARS and all 22 of `run_tests.py`'s configurations, then compares:

* RARS vs each configuration: integer registers except the layout-dependent
  ones (`ra`, `sp`, `gp`, `tp`, the buffer pointer), all FP registers, `fcsr`,
  output;
* each configuration vs the single-cycle model: everything, including `pc`,
  status and retired instructions.

While RARS is the reference, the generator avoids the places where RARS 1.6
deviates from the spec (listed in the script's docstring). `--no-rars` lifts
those limits and adds calls, the stack and misaligned accesses.

```
$ python3 tests/fuzz.py --count 8 --seed 7
fuzz: 8 programs x 22 configs vs RARS + single-cycle, seed 7 (indices 0-7): 0 failing, 1.8s
```

| Option | Meaning |
|--------|---------|
| `--count N`, `--seed S`, `--start I` | which programs (default 50, random seed) |
| `--emit` | print the program for `--seed`/`--start` and stop |
| `--no-rars` | compare the configurations only, with the wider generator |
| `--configs quick` | `run_tests.py`'s quick three: `single`, `forward`/`2bit` and `stall`/`static-nt` with penalty 1 |
| `--keep DIR` | where failing programs and diffs go (default `tests/fuzz_failures/`) |
| `--strict` | count differences only in the OF/UF flags (known RARS quirks) as failures |

## Adding a test

1. Write `tests/programs/<category>/<name>.s`. Start with a comment saying
   what it tests and why the expected values are what they are.
2. End it with `li a7, 10` and `ecall` (unless it tests a fault).
3. Add `@expect` lines for values that do not depend on addresses. If RARS
   can run it, run `python3 tests/check_rars.py tests/programs/<category>/<name>.s`;
   otherwise mark it `@rars no` and work the values out by hand.
4. `python3 tests/run_tests.py tests/programs/<category>/<name>.s -v`.

## Likely viva questions

* **How do you know the pipeline is correct?** It must reach the single-cycle
  model's exact final state on every program, under 21 pipeline
  configurations, including H&P's and odd latencies, plus thousands of random
  programs. The single-cycle model is itself checked against RARS.
  (`--hazard none` is the exception by design: it reads stale values, as
  the reference does.)
* **Why compare against RARS at all?** Two simulators that share code could
  share a bug. RARS is independent: the expectations were checked against
  it, and the fuzzer compares with it directly.
* **Why not compare cycle counts?** They depend on design choices (where
  branches resolve, unit latencies) with no single right answer. Only the
  architectural state has one. The one timing authority is the course's
  reference implementation, so `check_reference.py` compares its goldens
  exactly, cycles and statistics included.
* **What is `@varies` for?** `rdcycle` reads the cycle counter, which differs
  between models by design.
* **How do you know the pipeline's counters are right?** They reproduce
  the reference implementation's goldens (and get full marks from the
  course's evaluator) and lab sheets 2-4's figures exactly, and every
  program under every pipeline configuration satisfies `cycles = retired +
  stalls + flushes + 4`, which breaks as soon as one counter is incremented
  in the wrong place.
* **How do you test the debugger?** `check_repl.py` drives it like a user
  would and compares every stop with the single-cycle model.

## Likely code changes

| Change | Where |
|--------|-------|
| add a configuration to every test run | `CONFIGS` in `tests/run_tests.py` |
| a new annotation | `parse_annotations()` in `tests/annotations.py`, then use it in `run_tests.py` and `check_rars.py` |
| fuzz a new instruction | the instruction generators in `tests/fuzz.py` (check RARS models it correctly first) |
