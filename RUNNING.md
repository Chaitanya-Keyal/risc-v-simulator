# Running the simulator: submission, demo and tests

Everything needed to submit, build, run and check the simulator. Every
simulator output quoted below was produced by `./rvsim` on the current
code, and `make check` re-checks most of it (not the `h3_kernel` pipeline
figures of section 5: the course's lab 3 goldens come from an earlier
design).

## 1. Submitting

**Deadline: 25/11/2026, 23:59.** The file to upload is a zip named
`Final_<StudentID1>_<StudentID2>.zip`. One command makes it and checks it:

```bash
make submission ID1=<student id 1> ID2=<student id 2>
# ...
# running: rvsim sample.s --batch --hazard forward --predictor 2bit
# graded registers: x1..x31, pc, f0..f31, fcsr (65 values)
# register state match= 100% ,counter match = 100%
# Final_<ID1>_<ID2>.zip is ready to submit
```

The zip holds one folder, `Final_<ID1>_<ID2>/`, with the `Makefile` at its
top. It is made from the last commit (`git archive HEAD`, so commit first:
the command refuses to run with uncommitted changes), without the course's
evaluator package (`tests/evaluator/`) and handouts (`docs/handout/`), and
is then graded by the course's `evaluate.py`
exactly as the final evaluation does it. Upload the file as it is; do not
unzip and re-zip it.

To run the course's own steps by hand instead:

```bash
cp Final_<ID1>_<ID2>.zip /path/to/student_package/
cd /path/to/student_package
python3 evaluate.py Final_<ID1>_<ID2>.zip sample.s sample.txt --verbose
```

### What the evaluator does

| The evaluator | Here |
|---|---|
| copies the folder, deletes `*.o`, `*.d`, `rvsim`, **replaces `ui/` with its reference `ui/`**, runs `make` | `ui/` is that reference `ui/`, byte for byte (`make check` verifies it), and everything it needs from `core/` is the course's own code |
| runs `./rvsim prog.s --batch <options of the "# RUN:" line>`, no input, 10 s limit | the options are those of the course's `main.c`: `--hazard none\|stall\|forward`, `--predictor not-taken\|btfn\|1bit\|2bit`, `--single-cycle`, `--max-cycles N`; defaults `--hazard forward --predictor 2bit`. A million cycles (the default limit) take under a second |
| compares the registers the test's `# GRADE:` line selects: `int` = `x1`-`x31`, `pc` (32 values); `int+fp` = those plus `f0`-`f31`, `fcsr` (65 values) | the dump is printed by the reference `ui/` |
| compares the counters `cycles, retired, stalls, branches, mispredicts, jal, jalr, redirects, squashed` (with `--single-cycle` only `cycles`) | the statistics block is the course's `pipeline_format_stats()`, unchanged |

A run that crashes, exits with an error or takes longer than 10 s is
graded 0% on registers and on counters: under the scheme below, the
minimum for that test (3 + 2 marks).

### The marking scheme

Five hidden test programs, two of them floating point. Per test:

* **Registers: 12 marks if every graded register is right, otherwise 3.**
* **Counters: 2 to 8 marks**, in proportion to the share of counters that
  are right (0% gives 2, 50% gives 5, 100% gives 8).

Each part is averaged over the five tests, the two averages are added and
the sum is rounded up: 20 marks at most.

## 2. What you need

| For | Needs |
|-----|-------|
| building and running | `gcc`, `make`, Linux (WSL is fine) |
| the test suite (`make check`), `make submission` | `python3` (3.10 or newer, no packages), `git` |
| the RARS cross-check (optional) | Java and RARS 1.6 (`tests/check_rars.py` says where it looks) |

## 3. Build

```bash
make                 # builds ./rvsim; no warnings
make clean && make   # if anything looks stale
```

## 4. Run a program

```bash
./rvsim prog.s --batch                                  # forward unit, 2-bit predictor (the defaults)
./rvsim prog.s --batch --hazard stall --predictor btfn  # any combination
./rvsim prog.s --batch --single-cycle                   # one instruction per cycle
./rvsim prog.s --batch --trace                          # what each stage holds, every cycle
./rvsim prog.s                                          # the debugger (type help)
```

| Option | What it does |
|--------|--------------|
| `--batch` | run to the end, then print the final state |
| `--single-cycle` | the single-cycle model instead of the pipeline |
| `--hazard none\|stall\|forward` | the hazard unit: none at all (wrong values, on purpose), stall on every hazard, or forwarding with a load-use stall (default) |
| `--predictor not-taken\|btfn\|1bit\|2bit` | the branch predictor (default `2bit`) |
| `--max-cycles N` | stop after N clock cycles (default 1,000,000) |
| `--mem-size N` | memory size in bytes (default 1 MB) |
| `--trace` | with `--batch`: one line per cycle, `[cycle     7] IF 0x00000018 \| ID 0x00000014 \| EX ---------- \| ...` |

A `--batch` run prints, in order:

* `assembled 'prog.s' ok. entry point = 0x...`, then anything the program
  prints;
* the integer registers, the floating-point registers (raw bits) and
  `fcsr =0x00000011  (frm=0  flags: NV NX)`;
* `pc = ...` and `status = ECALL_EXIT   cycles = N` (after a fault, the
  status is `ILLEGAL_INSTRUCTION` or `MEM_FAULT` and the next line says
  what happened; `RUNNING` means the cycle limit was reached);
* with the pipeline, the statistics:
  ```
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
  ```

Debugger commands: `step [n]` (cycles), `run`, `break <addr>`,
`clearbreak <addr>`, `regs`, `pipe` (what each stage holds), `stats`,
`mem <addr> <len>`, `status`, `quit`.

### What a program may contain

The assembler is the course's. It accepts RV32I, M, F and the CSR
instructions in their standard form (`add rd, rs1, rs2`, `lw rd,
imm(rs1)`, `beq rs1, rs2, label`, `jal rd, label`, `jalr rd, imm(rs1)`,
`fadd.s fd, fs1, fs2[, rm]`), the directives `.word`, `.half`, `.byte`,
`.float`, `.align N` (a multiple of N bytes), `.text`, `.data`, `.globl`,
and only these pseudo-instructions: `li`, `la` (both always `lui` +
`addi`), `mv`, `nop`, `ret`, `j`, `fmv.s`, `fneg.s`, `fabs.s`, `frcsr`,
`fscsr`, `frrm`, `fsrm`, `frflags`, `fsflags`, `fsrmi`, `fsflagsi`, `csrr`,
`csrw`, `csrs`, `csrc`, `csrwi`, `csrsi`, `csrci`. There is no `beqz`,
`bnez`, `bgt`, `call`, `jr`, `not`, `.string` or `.space`, and `jal` and
`jalr` take every operand: `jal ra, label` (not `jal label`) and
`jalr ra, 0(t0)` (not `jalr t0`).

Code and data share one address space that starts at 0, in the order of
the source file, and the program starts at the label `main`. All registers
start at 0, `sp` included: a program that uses the stack sets `sp` first.
Memory is 1 MB. `ecall` with `a7 = 1` prints the integer in `a0`, with
`a7 = 10` it exits; any other value is ignored with a warning.

## 5. The demo

In the repository (in an unzipped submission, use the student package's
`sample.s` for the first line):

```bash
./rvsim tests/evaluator/sample.s --batch          # the evaluator's sample: prints 121, 85 cycles
R=tests/reference
./rvsim $R/lab1_skeleton/s1_alu.s --batch --single-cycle   # prints 2016, 41 cycles
./rvsim $R/lab3_hazards/h3_kernel.s --batch --hazard stall # 698 cycles; --hazard forward: 403
./rvsim $R/lab3_hazards/h3_kernel.s --batch --hazard none  # no hazard unit: the sort goes wrong
for p in not-taken btfn 1bit 2bit; do                      # 1856/261, 1432/49, 1506/86, 1476/71
  ./rvsim $R/lab4_branch/b1_patterns.s --batch --predictor $p | grep -E '^status|^mispredicts'
done
./rvsim $R/lab5_fp/f3_kernel.s --batch            # floating point: prints 1432536311, 222 cycles
./rvsim tests/programs/timing/load_use.s --batch --trace | head -12   # the load-use stall, cycle by cycle
./rvsim tests/programs/timing/loop_predictors.s      # debugger: break 0xc, run, regs, pipe, step, quit
```

`docs/notes/demo.md` is a longer script with what to say at each step.

## 6. Running the tests

```bash
make check
```

Under half a minute. Every script prints a summary line, and all of them
must pass (the counts grow as tests are added, and the time varies):

```
python3 tests/run_tests.py
121/121 programs passed under 13 configurations each
python3 tests/check_fp.py
single-cycle             760000 results, 0 wrong
pipeline, forwarding     190000 results, 0 wrong
pipeline, stalling       190000 results, 0 wrong
1140000/1140000 floating-point results match exact arithmetic (24 instructions, seed 1, 3.5 s)
python3 tests/check_reference.py
50/50 reference runs match the course's sample tests
python3 tests/check_evaluator.py
24/24 runs get full marks from the course's evaluator
```

What that covers:

* `tests/run_tests.py`: every program in `tests/programs/` under the
  single-cycle model and all 12 hazard unit x predictor combinations. With
  a hazard unit the program must end as the expectations written in its
  comments say, exactly as the single-cycle model ends it; the counters
  must add up, and equal the values that 28 programs pin in their
  comments (worked out by hand, as in `tests/programs/timing/`, or taken
  from the course's lab sheets, as in `tests/programs/labsheets/`).
* `tests/check_fp.py`: every floating-point instruction, under every
  rounding mode, against results computed with exact arithmetic.
* `tests/check_reference.py`: the course's sample tests
  (`tests/reference/`) against the reference simulator's own output, in
  full: registers, counters, messages, what each program prints, and the
  course's table of cycle counts. The lab 2 and lab 3 pipeline goldens
  come from the earlier designs of those labs, which differ in two ways
  (no branch prediction, `jal` resolved in EX), so for them the script
  builds a copy of the simulator with `jal` resolved in EX and runs it
  with `--predictor not-taken`; all of them match, including the
  deliberately wrong runs without a hazard unit.
* `tests/check_evaluator.py`: the course's evaluator (`tests/evaluator/`).
  `ui/` must be the reference `ui/`; the repository is built exactly as
  `evaluate.py` builds it; the sample and every lab 4 and lab 5 sample test
  are graded with `evaluate.py`'s own parser; and `evaluate.py` itself runs
  on the sample.

One program, or more detail:

```bash
python3 tests/run_tests.py tests/programs/timing/load_use.s   # one file, 13 configurations
python3 tests/run_tests.py -v                    # name every program
python3 tests/check_evaluator.py -v              # every graded run, by name
```

Optional, slower checks:

```bash
make fuzz                     # 500 random programs: every model must agree
make fuzz COUNT=5000 SEED=7
python3 tests/check_rars.py   # the programs' expected values against RARS 1.6 (needs Java + RARS)
```

### Writing a test of your own

For the course's evaluator, a test is a program with a `# RUN:` line (the
options) and, for floating point, a `# GRADE: int+fp` line, plus the
expected output:

```bash
./rvsim mytest.s --batch --hazard stall --predictor btfn > mytest.txt
cd tests/evaluator && python3 evaluate.py ../.. /path/to/mytest.s /path/to/mytest.txt -v
```

For this repository's own suite, put the program in `tests/programs/` and
write what it must compute in comments (`tests/README.md` has the format):

```asm
# @expect a0=55 t1=0x37
# @expect-counters forward/* cycles=13 stalls=1
```

## 7. If something goes wrong

| Symptom | What to do |
|---------|------------|
| `./rvsim: No such file` | run `make` first |
| `make submission` says usage | give both ids: `make submission ID1=... ID2=...` |
| `make submission` lists uncommitted changes | commit what belongs in the submission (`git add <files> && git commit`) and delete scratch files, then run it again |
| the evaluator says `Cannot build from source` | run `make check`: it builds exactly as the evaluator does and says why |
| `assembly error (line N): unknown instruction or directive` | the course's assembler has few pseudo-instructions (section 4): write the real instruction, e.g. `bne t0, x0, loop` for `bnez t0, loop` |
| `status = MEM_FAULT` at an address like `0xfffffffc` | the program uses the stack but never set `sp` (it starts at 0): add `lui sp, 0x10` at the start |
| `status = RUNNING` at the end | the program hit the cycle limit (an endless loop?); raise it with `--max-cycles 10000000` |
| `(sim)` prompt appears | you ran without `--batch`: that is the debugger; `quit` leaves |
| wrong values with `--hazard none` | expected: that pipeline has no hazard handling, as in the reference |
| a test fails after an edit | `python3 tests/run_tests.py FILE` shows each difference |
