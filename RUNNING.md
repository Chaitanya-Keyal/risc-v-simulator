# Running the simulator: submission, demo and tests

Everything needed to submit, build, run and check the simulator. Every number
below is printed by the simulator itself and checked by `make check`.

## 1. Submitting

The course evaluates the assignment automatically with its `evaluate.py`
(the student package is in `tests/evaluator/`, as handed out). It needs a zip
named `FA_<StudentID1>_<StudentID2>.zip` holding one folder of the same name,
with the `Makefile` at its top. One command makes it and checks it:

```bash
make submission ID1=<student id 1> ID2=<student id 2>
# ...
# running: rvsim sample.s --batch --hazard forward --predictor 2bit
# register state match= 100% ,counter match = 100%
# FA_<ID1>_<ID2>.zip is ready to submit
```

The zip is built from the last commit (`git archive HEAD`: commit first;
nothing uncommitted or built goes in), without the course's evaluator
package, and then graded by that `evaluate.py` exactly as in the final
evaluation. To run the course's own steps by hand instead:

```bash
cp FA_<ID1>_<ID2>.zip /path/to/student_package/
cd /path/to/student_package
python3 evaluate.py FA_<ID1>_<ID2>.zip sample.s sample.txt --verbose
```

What the evaluator does, and why this simulator passes it:

| The evaluator | Here |
|---|---|
| copies the folder, deletes `*.o`, `*.d`, `rvsim`, **replaces `ui/` with its reference `ui/`**, runs `make` | `ui/` already is that reference `ui/`, byte for byte (`make check` verifies it), and it builds against `core/sim_engine.h`, the `SimEngine` interface it expects; our own display code lives in `app/` |
| runs `./rvsim prog.s --batch <options of the "# RUN:" line>`, stdin closed, 10 s limit | the options are independent: `--hazard none\|stall\|forward`, `--predictor not-taken\|btfn\|1bit\|2bit`, `--single-cycle`, `--max-cycles N`; defaults `--hazard forward --predictor 2bit` |
| compares `x1`-`x31` and `pc` ("register state") and `cycles, retired, stalls, branches, mispredicts, jal, jalr, redirects, squashed` ("counters") | the dump is printed by the reference `ui/`; the statistics block is the reference's line for line (`pipeline_format_stats()`) |

`make check` runs the evaluator's own grading code on the sample and on all
42 gradable runs of the course's sample tests: every one gets full marks.

## 2. What you need

| For | Needs |
|-----|-------|
| building and running | a C compiler (`gcc` or `clang`), `make`, Linux or macOS (WSL is fine) |
| the test suite (`make check`), `make submission` | `python3` (3.8 or newer), no packages; `git` |
| the RARS cross-check (optional) | Java and RARS 1.6 (`tests/check_rars.py` says where it looks) |

## 3. Build

```bash
make                 # builds ./rvsim; no warnings
make clean && make   # if anything looks stale
```

## 4. Run a program

```bash
./rvsim prog.s --batch                                  # forwarding, 2-bit predictor (the defaults)
./rvsim prog.s --batch --hazard stall --predictor btfn  # any combination
./rvsim prog.s --batch --single-cycle                   # the reference: one instruction per cycle
./rvsim prog.s                                          # interactive debugger (type help)
echo 5 | ./rvsim prog.s --batch                         # a program that reads input
```

A `--batch` run prints, in order (this part is the course's reference
`ui/`):
* `assembled 'prog.s' ok. entry point = 0x...`, then anything the program
  prints;
* the integer registers (`x0 /zero=0x00000000 ...`) and `pc = ...`;
* `status = ECALL_EXIT   cycles = N` (or the fault, with its message);
* with the pipeline, the statistics block:
  ```
  pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
  retired         = 53
  CPI             = 1.283
  stalls          = 5
  forwards        = 36
  branches        = 5
  mispredicts     = 2
  accuracy        = 60.0%
  jal             = 1
  jalr            = 1
  redirects       = 3
  squashed        = 6
  ```

and then, only when asked: `--stats` (where the cycles went),
`--fregs` (the f registers and `fcsr`), `--diagram`, `--dump-mem`.

| Option | What it does |
|--------|--------------|
| `--single-cycle` | the single-cycle reference model |
| `--hazard none\|stall\|forward` | the hazard unit: none at all (wrong values, as in the reference), stall on every hazard, or forwarding with load-use stalls (default) |
| `--predictor NAME` | `not-taken`, `btfn`, `1bit`, `2bit` (default); also `static-nt`, `static-t`, `gshare` |
| `--max-cycles N` | stop after N clock cycles (default 1,000,000) |
| `--trace` | before every cycle, what each stage holds: `[cycle     7] IF 0x00000018 \| ID 0x00000014 \| ...` |
| `--stats` | after the dump: where the cycles went, and lab sheet 3's summary line |
| `--fregs` | after the dump: the f registers and `fcsr =0x00000001  (frm=0  flags: NX)` |
| `--diagram` | after the dump: the instruction x cycle chart of the first 32 instructions |
| `--dump-mem ADDR LEN` | after the dump: a memory range |
| `--lab N` | behave as lab N's own reference simulator (see section 7) |
| `--pipeline`, `--pipeline-forward` | lab sheets 2 and 3's own figures (section 7) |
| `--latency hp` | multi-cycle FP/M units (4/7/25 cycles) instead of 1 cycle |

Debugger commands: `step [n]` (cycles), `run`, `break <addr>`,
`clearbreak <addr>`, `regs`, `fregs`, `mem <addr> <len>`, `stats`, `pipe`
(what each stage holds), `status`, `quit`.

## 5. The demo

```bash
./rvsim tests/evaluator/sample.s --batch          # the evaluator's sample: prints 121, 68 cycles
R=tests/reference
./rvsim $R/lab1_skeleton/s1_alu.s --batch --single-cycle   # lab 1: prints 2016, 41 cycles
./rvsim $R/lab3_hazards/h3_kernel.s --batch --hazard stall # 698 cycles; --hazard forward: 403
for p in not-taken btfn 1bit 2bit; do                      # lab 4: 1856/261, 1432/49, 1506/86, 1476/71
  ./rvsim $R/lab4_branch/b1_patterns.s --batch --predictor $p | grep -E '^status|^mispredicts'
done
./rvsim $R/lab5_fp/f3_kernel.s --batch --hazard forward --fregs   # lab 5: prints 1432536311, 222 cycles
./rvsim tests/t1_counted_loop.s --batch --trace | grep -E '^\[cycle +(7|8)\]'   # a mispredict: 2 bubbles
./rvsim docs/examples/no_hazards.s --batch --diagram   # the ideal pipeline chart
./rvsim tests/sample1_sum_loop.s                        # debugger: break 0x10, run, regs, step, quit
```

`docs/notes/demo.md` is a longer script with explanations, and
`docs/notes/labs.md` maps every lab sheet to the code.

## 6. Running the tests

```bash
make check
```

About 10 seconds. It must end with these five lines, all passing (the
counts grow as tests are added):

```
167/167 programs passed under 22 configurations each
14/14 debugger sessions matched the single-cycle model under 21 pipeline configurations
7/7 command-line checks passed
67/67 reference runs matched the course's goldens
42/42 runs got full marks from the course's evaluator
```

What that covers:
* `tests/check_evaluator.py`: the course's evaluation (`tests/evaluator/`).
  `ui/` must be the reference `ui/`; the repository is built exactly as
  `evaluate.py` builds it; the sample and every gradable sample-test run are
  graded with `evaluate.py`'s own parser (all registers, all counters, the
  status); and `evaluate.py` itself runs on the sample.
* `tests/check_reference.py`: the course's sample tests (`tests/reference/`,
  three programs per lab) against the reference simulator's output for every
  run, byte for byte, and the lab 1 programs' published cycle counts.
* `tests/run_tests.py`: every program in `tests/`, `tests/programs/` and
  `docs/examples/`, under the single-cycle model and 21 pipeline
  configurations. Each run must give the registers, memory, output and
  `fcsr` written in the program's `@expect` comments, all runs must agree,
  and `cycles = retired + stalls + flushes + 4` must hold.
* `tests/check_repl.py`: debugger sessions stop in the same state in every
  model.
* `tests/check_cli.py`: the lab sheets' commands and figures, the option
  checks, `--max-cycles`.

One program, or a quicker run:

```bash
python3 tests/check_evaluator.py -v             # every graded run, by name
python3 tests/run_tests.py tests/t1_fp_arith.s  # one file, all configurations
python3 tests/run_tests.py --quick              # 3 configurations instead of all
```

The course's other recipe, for its sample tests, works too: copy a lab's
programs into `tests/` and its goldens into `tests/expected/`, then `make
test` compares them.

Optional, slower checks:

```bash
python3 tests/check_rars.py   # compare final states with RARS 1.6 (needs Java + RARS)
make fuzz                     # 200 random programs under every configuration
```

## 7. The labs' own simulators

During the semester each lab had its own reference simulator, and the
course's per-lab sample tests (`tests/reference/`) were made with them. Two
of them gave the same options other meanings, which `--lab N` reproduces:

| `--lab` | Lab | What changes |
|---|---|---|
| 1 | simulator basics | the single-cycle model |
| 2 | the pipeline | hazard unit `none` (no hazard handling), no predictor, lab 2's shorter statistics block |
| 3 | hazards and forwarding | no predictor (`--hazard` as given), lab 3's statistics block |
| 4, 5 | branch prediction, FP | the defaults: what the final evaluation runs |

For example `./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --lab
3 --hazard none` prints `510791112`: the sort collapses without hazard
handling, exactly as the reference does.

Lab sheets 2 and 3's tables need a slightly different pipeline again
(stalls that also wait for WB, 1-cycle flushes). `--pipeline` and
`--pipeline-forward` keep it, so the sheets' commands print the sheets'
numbers:

```bash
./rvsim tests/sample1_sum_loop.s --pipeline | tail -1
# pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038 ...
./rvsim tests/micro.s --pipeline-forward | tail -1   # cycles=9 stalls=0 fwd_ex=2 fwd_mem=1
```

## 8. If something goes wrong

| Symptom | What to do |
|---------|------------|
| `./rvsim: No such file` | run `make` first |
| `make submission` says usage | give both ids: `make submission ID1=... ID2=...` |
| the evaluator says `Cannot build from source` | run `make check`: it builds exactly as the evaluator does and says why |
| it sits there doing nothing | the program is reading input: type it, or pipe it (`echo 5 \| ./rvsim ...`) |
| `(sim)` prompt appears | you ran without `--batch`: that is the debugger; `quit` leaves |
| `assembly error (line N): ...` | the message names the problem; the assembler accepts RARS syntax |
| `status = RUNNING` at the end | the program hit `--max-cycles` (an infinite loop?); raise it with `--max-cycles 10000000` |
| no f registers in the dump | the course's `ui/` prints none; add `--fregs` |
| wrong values with `--hazard none` | expected: that pipeline has no hazard handling, as in the reference |
| a test fails after an edit | `python3 tests/run_tests.py FILE -v`, `python3 tests/check_evaluator.py -v` or `python3 tests/check_reference.py -v` shows each difference |
