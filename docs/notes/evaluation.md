# How the course grades the simulator, and how this repository checks it

The final evaluation is automatic. The course's script `evaluate.py` (in
`tests/evaluator/`, as handed out in the self-check package) builds the
submitted source with the course's reference `ui/` in place of ours, runs
five hidden test programs with the options each one names, and compares the
final registers and the pipeline counters with the reference simulator's
output; a code-similarity check (MOSS) runs alongside. This note describes
what the instructor announced, what `evaluate.py` does step by step, how the
marks are computed (with worked examples), how the zip is made, and which
check in this repository guards each step, with the evidence that the
simulator reproduces the reference: the evaluator's sample output byte for
byte, and every one of the course's sample-test goldens.

## 1. What the instructor announced

* The final evaluation is automatic, with `evaluate.py` from the course's
  self-check package, plus a code-similarity check (MOSS).
* Five hidden test programs. Two use the F extension; the other three cover
  RV32I, the pipeline and the M extension. A test may use any combination
  of `--hazard none|stall|forward` and `--predictor
  not-taken|btfn|1bit|2bit`, or `--single-cycle`.
* Marks per test: **registers** 12 if every graded register is right,
  otherwise 3; **counters** from 2 to 8, linear in the share of graded
  counters that are right (0% gives 2, 50% gives 5, 100% gives 8). Each of
  the two parts is averaged over the five tests, the two averages are
  added, and the sum is rounded up to the next integer: 20 at most.
* A test's `# GRADE:` line chooses the registers: `int` grades x1..x31 and
  pc (32 values), `int+fp` grades those and f0..f31 and fcsr (65 values).
* The counters graded are `cycles`, `retired`, `stalls`, `branches`,
  `mispredicts`, `jal`, `jalr`, `redirects` and `squashed`; with
  `--single-cycle`, only `cycles`. `forwards`, `CPI` and `accuracy` are not
  graded.
* Submission: one zip named `Final_<ID1>_<ID2>.zip`, deadline 25/11/2026
  23:59. `make submission ID1=<ID1> ID2=<ID2>` builds and checks it here.
* The evaluator replaces `ui/` with its reference `ui/`, which needs
  `cpu_read_freg()`, `cpu_freg_abi_name()`, `cpu_frm()`, `cpu->fcsr` and
  `FFLAG_NV/DZ/OF/UF/NX` from `core/cpu_state.h`. A tree without them
  cannot be built and scores 0 on every test.

## 2. What `evaluate.py` does

`python3 evaluate.py <source folder or zip> <test.s> <expected.txt>
[--verbose]`. Step by step, from its `main()`:

1. **Checks its inputs.** The source must exist, the program and the
   expected file must be files, and `ref_ui/` must sit next to the script.
   Otherwise it prints `error: ...` and exits with code 2.
2. **Reads the `# GRADE:` line** (`grade_keys()`): the first line matching
   `# GRADE: <word>`. `int` (also the default when there is no such line)
   selects `INT_KEYS`, x1..x31 and pc; `int+fp` adds `FP_KEYS`, f0..f31 and
   fcsr. Any other word is an error (exit code 2). x0 is never graded.
3. **Reads the expected output** (`parse_dump()`): the register values
   (`x1`..`x31` by regular expression on the dump's `x5 /t0  =0x...`
   cells, `f0`..`f31` likewise, `pc =`, `fcsr =`), the `status =` word,
   `cycles =` from the status line, and every `name = value` line whose
   name is one of the graded counters. If a graded register is missing it
   exits with code 2 ("does not look like a Lab 5 rvsim --batch dump").
4. **Builds** (`prepare_and_build()`). A zip is unpacked into a temporary
   folder (refusing any member whose path would escape it); the project root
   is the folder that holds a `Makefile`, either at the top or in the only
   subfolder that has one. That folder is copied, leaving out `.git`,
   `__MACOSX`, `rvsim`, `rvsim.exe` and every `*.o`, `*.d`, `*.a`, `*.so`,
   so nothing pre-built survives. `ui/` is deleted and replaced by
   `ref_ui/`. Then plain `make` runs (180 s limit), and `./rvsim` must
   exist and be executable. If any of this fails it prints
   `Cannot build from source` and a reason, and exits with code 1.
5. **Takes the options from the `# RUN:` line** (`run_options()`): only
   the first line matching `# RUN:` counts. Its text is split like a shell
   command line (`shlex.split`), leading words are dropped until one starts
   with `--` (so `# RUN: mylabel --hazard stall` is allowed), and `--batch`
   and `--trace` are removed. With no `# RUN:` line there are no options,
   which means the defaults, `--hazard forward --predictor 2bit`.
6. **Runs** `./rvsim prog.s --batch <options>` in the temporary folder (the
   program is copied there as `prog.s`), with standard input empty
   (`/dev/null`) and a 10 s limit. If it runs longer, is killed by a
   signal, or exits with a code other than 0, the result is printed as
   `register state match= 0% ,counter match = 0%` with the reason, and the
   script exits with code 1.
7. **Compares.** Every graded register of the run against the expected
   value, and every graded counter that appears in the expected file. That
   is why `--single-cycle` grades only `cycles`: its dump has no
   statistics block, so the expected file has no other counter. It prints
   `register state match= X% ,counter match = Y%`, the share of matching
   registers and counters. If the final `status` differs, a `note:` line
   says so, but the status is not itself graded. `--verbose` lists every
   mismatch. It exits with code 0 whatever the percentages are.

An undocumented `--raw` flag, "used by the batch grader", adds a line with
the exact counts, so the grader does not work from rounded percentages.

What it prints for this repository and the sample (from `tests/evaluator/`,
`python3 evaluate.py ../.. sample.s sample.txt --verbose`):

```
running: rvsim sample.s --batch --hazard forward --predictor 2bit
graded registers: x1..x31, pc, f0..f31, fcsr (65 values)
register state match= 100% ,counter match = 100%
```

And against a copy of `sample.txt` in which fcsr was changed to 0x00000010
and `stalls` to 7 (so that something mismatches), with `--verbose --raw`:

```
running: rvsim sample.s --batch --hazard forward --predictor 2bit
graded registers: x1..x31, pc, f0..f31, fcsr (65 values)
register state match= 98.5% ,counter match = 88.9%
RAW reg=64/65 cnt=8/9
  register fcsr expected 0x00000010  got 0x00000011
  counter  stalls       expected 7  got 6
```

A copy of `sample.s`, saved as `sc_sample.s`, whose `# RUN:` line was
changed to `# RUN: single --single-cycle --trace` (with an expected file
made by `./rvsim` itself, only to show the mechanics) runs as
`rvsim sc_sample.s --batch --single-cycle`: the label and `--trace` are
dropped. It is graded on one counter: `RAW reg=65/65 cnt=1/1`.

## 3. The marks

Per test, from the two percentages: registers give 12 marks at 100% and 3
below it (the percentage itself does not matter, 98.5% is worth the same
as 0%), and counters give 2 + 6 x (share right). The two averages over the
five tests are added and rounded up. Worked out with exact fractions:

* **Everything right.** Registers 12 x 5 / 5 = 12, counters 8 x 5 / 5 = 8:
  20.
* **One test with one wrong register** (say fcsr, as in the edited run
  above, but all counters right). Registers (4 x 12 + 3) / 5 = 51/5 =
  10.2, counters 8: 18.2, rounded up to **19**. One wrong bit in one
  register of one test costs 9 marks of that test's 12; averaged, 1.8.
* **One test with 6 of its 9 counters right**, everything else right.
  That test's counters are worth 2 + 6 x 6/9 = 6, so the counters average
  (4 x 8 + 6) / 5 = 38/5 = 7.6; with registers 12 the sum is 19.6, rounded
  up to **20**. Rounding up absorbs small counter losses.
* **A `--single-cycle` test with the wrong cycle count.** It has one graded
  counter, so it is all or nothing: 2 instead of 8. Counters (4 x 8 + 2) /
  5 = 6.8, sum 18.8, rounded up to **19**.
* **Two F tests, each with one wrong register and 8 of 9 counters right**
  (the edited run above, twice). Registers (2 x 3 + 3 x 12) / 5 = 42/5 =
  8.4; counters (2 x (2 + 6 x 8/9) + 3 x 8) / 5 = 116/15, about 7.733; sum
  242/15, about 16.13, rounded up to **17**.

The register part dominates: it is all or nothing per test and spans 9
marks, while one wrong counter of a pipeline test costs 6/9 of a mark of
that test (only in a `--single-cycle` test, whose one counter is `cycles`,
is a counter worth all 6). An F test needs all 65 values right, fcsr
included, so one wrong flag is as costly as a wrong integer result.

A run that crashes, times out or exits with an error is printed as 0% /
0%, and per the announcements a tree that cannot be built scores 0 on every
test.

## 4. The submission

`make submission ID1=<ID1> ID2=<ID2>` (the `submission` target of the
`Makefile`):

1. refuses to run without both ids, and refuses when `git status
   --porcelain` prints anything: uncommitted changes, and also untracked
   files that `.gitignore` does not cover, would be missing from the zip,
   so it lists them and stops;
2. deletes any old `Final_<ID1>_<ID2>.zip` and makes a new one with
   `git archive --format=zip --prefix=Final_<ID1>_<ID2>/ ... HEAD`, leaving
   out `tests/evaluator` and `docs/handout` (the course's own files). The
   zip therefore holds one folder, `Final_<ID1>_<ID2>/`, with the `Makefile`
   at its top, which is what `evaluate.py`'s `find_project_root()` expects;
3. runs `evaluate.py` on the zip itself with the sample, `--verbose`, the
   way the final evaluation will, and stops with an error unless it prints
   `register state match= 100% ,counter match = 100%` (`evaluate.py` itself
   exits with code 0 whatever the percentages, so the target checks the
   line);
4. prints `Final_<ID1>_<ID2>.zip is ready to submit`.

Upload the zip as it is.

## 5. Each step, and what guards it here

| what the evaluator needs | how this repository makes sure |
|---|---|
| the tree builds with the reference `ui/` | `ui/` is the reference `ui/`, byte for byte, and `core/` (the course's) provides everything it uses; `tests/check_evaluator.py` checks both and builds with `evaluate.py`'s own `prepare_and_build()` |
| a clean build from a copy, with no pre-built files | the `Makefile` builds every object from source; a clean copy builds with no warning under `-Wall -Wextra` |
| the options of any `# RUN:` line | `main.c` accepts all of them; an option it does not understand is a warning on standard error, never an error, so a stray word cannot make the run exit with code 1 (`assumptions.md`) |
| `--batch` never waits for input | `run_batch()` (the course's `ui/`) reads nothing; the scripts here run every program with standard input empty (`/dev/null`), as `evaluate.py` does |
| 10 s per run | an endless loop stops at the default limit of 1,000,000 cycles; that takes about 0.2 s in the pipeline here |
| the dump format | printed by the reference `ui/`; the statistics block is the course's `pipeline_format_stats()`, unchanged |
| the right registers and counters | `tests/check_evaluator.py`, `tests/check_reference.py` and the evidence in section 7 |

## 6. The two checks that imitate the evaluation

### `tests/check_evaluator.py`

It imports the course's `evaluate.py` and uses its functions, so that what
it checks is what the final evaluation does:

* `ui/cli_display.c` and `ui/cli_display.h` must equal the files in
  `tests/evaluator/ref_ui/` byte for byte, so our build is the evaluator's
  build;
* it builds the repository with `evaluate.prepare_and_build()` (a clean
  copy, `ref_ui/` swapped in, plain `make`);
* it runs every test it can grade the way `evaluate.py` runs one (the
  program copied as `prog.s`, `--batch` and the options, standard input
  closed, `evaluate.RUN_TIMEOUT_S`), and grades it with `evaluate.py`'s own
  `parse_dump()`, register lists and counter list: the evaluator's sample
  (65 registers), every `# RUN:` line of the course's lab 4 sample tests
  (32 registers, as `int`) and of the lab 5 ones (65, as `int+fp`). It is
  stricter than `evaluate.py` in one way: the status must match too;
* it runs `evaluate.py` itself, end to end, on the sample and requires
  `register state match= 100% ,counter match = 100%`.

The lab 4 and lab 5 sample tests have several `# RUN:` lines each, and
`evaluate.py` would use only the first; `check_evaluator.py` grades every
one of them, with its own regular expression for the lines and
`options.split()` for the options. Its final line, from `make check`:

```
24/24 runs get full marks from the course's evaluator
```

(1 sample run, 15 lab 4 runs, 8 lab 5 runs; `-v` names each one.) In a
copy without `tests/evaluator/` (the submission zip leaves it out) it
prints `skipped: ...` and passes.

### `tests/check_reference.py`

It compares the simulator with the course's sample tests in
`tests/reference/` (15 programs, three per lab, with the reference
simulator's output for every `# RUN:` line in `expected/`). For each run it
compares, in full: every x register, every f register and fcsr (where the
golden has them), pc, the status, the fault message line, what the program
printed, and every counter. It also checks what each program must print
(from the folder's `README.md`) and the cycle counts of the course's
"Cycles references" table (single-cycle for every program, and the pipeline
with its default options for labs 4 and 5).

The lab 4 and lab 5 goldens, and every single-cycle golden, were made by
the final design, and `./rvsim` must reproduce them as they are. The
pipeline goldens of labs 2 and 3 were made by the earlier designs of those
labs, which had no branch prediction and resolved `jal` in EX like a
branch. For those, the script copies the sources to a temporary folder,
deletes the one line of `predict_next()` that makes IF redirect a `jal`,
builds that copy, and runs it with `--predictor not-taken` (and
`--hazard none` for lab 2, which had no hazard unit). Every one of the 12
lab 2 and lab 3 pipeline goldens then matches exactly (their older
statistics blocks have no `branches`, `mispredicts`, `jal` or `jalr`
lines, and lab 2's none for `stalls` or `forwards` either; every counter
they have is compared), and the 6 single-cycle goldens of those
labs match `./rvsim` itself. Among them are the three lab 3 runs without a
hazard unit, which compute wrong values on purpose: stale registers send
each of them into an `ILLEGAL_INSTRUCTION` fault, one of them at the odd
address 0x0000000a, and the pc, the fault message, the registers and the
counters all match. That shows the stale-value, fault and counter behaviour
of this pipeline is the reference's, and that on these 12 runs the
earlier designs show no difference from the final one other than those
two. The final line:

```
50/50 reference runs match the course's sample tests
```

## 7. The evidence

All from runs of the current code.

* **The evaluator's sample, byte for byte.** Run from `tests/evaluator/`
  with the options of its `# RUN:` line,
  `../../rvsim sample.s --batch --hazard forward --predictor 2bit` prints
  exactly `sample.txt` (`cmp` finds no difference), including the
  ungraded `forwards = 50`, `CPI = 1.232` and `accuracy = 60.0%`.
* **The lab 5 goldens, byte for byte.** The first line of a golden names
  the program as the reference was given it (`tests/f1_broad.s`); run with
  the program at that path and the options of its `# RUN:` line, all 8
  lab 5 runs print their golden exactly.
* **The lab 4 goldens** were made with an older `ui/` that printed no f
  registers. Apart from that block (which is all zero there), all 15 lab 4
  runs print their golden exactly, `forwards` included.
* **Every golden in full**, labs 2 and 3 through the earlier-design build:
  `check_reference.py`'s `50/50` above.
* **Graded as the course grades:** `check_evaluator.py`'s `24/24` above,
  and `evaluate.py` itself at 100% / 100% on the sample (section 2).
  `make submission` runs the same check on the zip it builds.

What the evidence cannot show is the five hidden programs. They are
written for the final design, as the sample and the lab 4 and lab 5 sample
tests are, and `testing.md` describes the rest of what is checked: 121
programs under 13 configurations each, 1,140,000 floating-point results
against exact arithmetic, and random programs on which every model must
agree.
