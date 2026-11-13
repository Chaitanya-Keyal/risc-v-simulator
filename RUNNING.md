# Running the simulator: demo and tests

Everything needed to build, run and check the simulator, in the order you
would do it in the lab. Every number below is printed by the simulator itself
and checked by `make check`.

## 1. What you need

| For | Needs |
|-----|-------|
| building and running | a C compiler (`gcc` or `clang`), `make`, Linux or macOS (WSL is fine) |
| the test suite (`make check`) | `python3` (3.8 or newer), no packages |
| the RARS cross-check (optional) | Java and RARS 1.6 (`tests/check_rars.py` says where it looks) |

## 2. Build

```bash
make                 # builds ./rvsim; no warnings
make clean && make   # if anything looks stale
```

## 3. Which lab a command runs

The course's reference simulator is a different program in each lab, and the
same command means different things in them (plain `--batch` is the
single-cycle model in lab 1 but a pipeline in lab 2). This one simulator does
all five labs; the options you give, as the course's tests give them, pick
the lab:

| You run | Lab | What runs |
|---------|-----|-----------|
| `./rvsim prog.s --batch` | 2 (or 1) | the pipeline with **no hazard handling** and no prediction. If the program needs hazard handling (it is not a lab 2 program), you get the single-cycle model's run instead, as lab 1 runs it, so the registers are never wrong |
| `./rvsim prog.s --batch --hazard none\|stall\|forward` | 3 | that hazard unit, no prediction |
| `./rvsim prog.s --batch --predictor not-taken\|btfn\|1bit\|2bit` | 4 | forwarding and that predictor |
| `./rvsim fp_prog.s --batch [--hazard ...]` (a program with FP instructions) | 5 | forwarding (or `--hazard stall`) and the 2-bit predictor |
| `./rvsim prog.s --batch --single-cycle` | any | the single-cycle reference model ("the oracle") |
| `./rvsim prog.s --batch --lab N` | N | lab N's simulator exactly, whatever the program |

Options you give always win over a lab's defaults (`--lab 3 --predictor
2bit` is lab 3's output format with a predictor). The output of each lab is
the reference simulator's, byte for byte: `tests/reference/` holds the
course's sample tests with the reference's output for every run, and `make
check` compares all of them.

## 4. Run a program

```bash
./rvsim prog.s --batch --lab 5          # the finished pipeline: forwarding, 2-bit predictor
./rvsim prog.s --batch --single-cycle   # the reference: one instruction per cycle
./rvsim prog.s                          # interactive debugger (type help)
echo 5 | ./rvsim prog.s --batch --lab 5 # a program that reads input
```

A `--batch` run prints, in order:
* `assembled 'prog.s' ok. entry point = 0x...`, then anything the program
  prints;
* the integer registers (`x0 /zero=0x00000000 ...`);
* if the program used floating point, the f registers and
  `fcsr =0x00000001  (frm=0  flags: NX)`;
* `pc = ...` and `status = ECALL_EXIT   cycles = N` (or the fault, with its
  message);
* with the pipeline, the lab's statistics block, for example lab 4's:
  `pipeline = 5-stage, hazard unit 'forward', predictor '2bit'`, `retired`,
  `CPI`, `stalls`, `forwards`, `branches`, `mispredicts`, `accuracy`, `jal`,
  `jalr`, `redirects`, `squashed`. `--stats` adds where the cycles went.

The options you are likely to need:

| Option | What it does |
|--------|--------------|
| `--single-cycle` | the single-cycle reference model |
| `--hazard none\|stall\|forward` | the hazard unit: none at all, stall on every hazard, or forwarding with load-use stalls |
| `--predictor NAME` | `not-taken`, `btfn`, `1bit`, `2bit` (also `static-nt`, `static-t`, `gshare`) |
| `--lab N` | behave as lab N's simulator (1 to 5) |
| `--trace` | one line per cycle: the pc in each stage |
| `--diagram` | the instruction x cycle chart of the first 32 instructions |
| `--stats` | statistics for the single-cycle model too; details for the pipeline |
| `--pipeline`, `--pipeline-forward` | lab sheets 2 and 3's own figures (see below) |
| `--latency hp` | multi-cycle FP/M units (4/7/25 cycles) instead of 1 cycle |
| `--max-cycles N` | stop after N instructions (default 1,000,000) |
| `--dump-mem ADDR LEN` | print a memory range at the end |

Debugger commands: `step [n]` (cycles), `run`, `break <addr>`,
`clearbreak <addr>`, `regs`, `fregs`, `mem <addr> <len>`, `stats`, `pipe`
(what each stage holds), `status`, `quit`.

## 5. The demo, lab by lab

The course's own sample programs, with the reference simulator's figures:

**Lab 1 - simulator basics (single-cycle)**
```bash
./rvsim tests/reference/lab1_skeleton/s1_alu.s --batch    # prints 2016, 41 cycles
./rvsim tests/sample1_sum_loop.s                          # debugger: break 0x10, run, regs, step, quit
```

**Lab 2 - the pipeline, no hazard handling**
```bash
./rvsim tests/reference/lab2_pipeline/p1_broad.s --batch  # 113 cycles = 91 + 4 + 2 x 9 redirects
./rvsim docs/examples/no_hazards.s --batch --hazard forward --diagram   # the ideal pipeline chart
```

**Lab 3 - hazard detection and forwarding**
```bash
R=tests/reference/lab3_hazards
./rvsim $R/h3_kernel.s --batch --hazard forward   # prints 1939: 461 cycles, 36 stalls, 191 forwards
./rvsim $R/h3_kernel.s --batch --hazard stall     # 749 cycles, 324 stalls
./rvsim $R/h3_kernel.s --batch --hazard none      # prints 510791112: the sort collapses without hazard handling
```

**Lab 4 - branch prediction**
```bash
for p in not-taken btfn 1bit 2bit; do
  ./rvsim tests/reference/lab4_branch/b1_patterns.s --batch --predictor $p | grep -E '^status|^mispredicts'
done                                   # 1856/261, 1432/49, 1506/86, 1476/71
./rvsim tests/t1_counted_loop.s --batch --predictor 2bit --trace | grep -E '^.cycle (7|8|11|12|13)\]'
```

**Lab 5 - floating point**
```bash
R=tests/reference/lab5_fp
./rvsim $R/f3_kernel.s --batch --hazard forward   # prints 1432536311: 222 cycles, 9 stalls, 143 forwards
./rvsim $R/f3_kernel.s --batch --hazard stall     # 449 cycles, 236 stalls
./rvsim $R/f2_special.s --batch --hazard forward | sed -n '/fp registers/,/^fcsr/p'   # IEEE special cases
```

**Lab sheets 2 and 3's own figures.** The sheets' tables use a slightly
different pipeline from the reference simulator's tests (stalls that also
wait for WB, 1-cycle flushes). `--pipeline` and `--pipeline-forward` keep
those, so the sheets' commands still print the sheets' numbers:
```bash
./rvsim tests/sample1_sum_loop.s --pipeline | tail -1
# pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038 ...
./rvsim tests/micro.s --pipeline-forward | tail -1   # cycles=9 stalls=0 fwd_ex=2 fwd_mem=1
```

`docs/notes/demo.md` is a longer script with explanations, and
`docs/notes/labs.md` maps every sheet to the code.

## 6. Running the tests

```bash
make check
```

About 5 seconds. It must end with these four lines, all passing (the
counts grow as tests are added):

```
169/169 programs passed under 22 configurations each
14/14 debugger sessions matched the single-cycle model under 21 pipeline configurations
6/6 command-line checks passed
88/88 reference runs matched the course's goldens
```

What that covers:
* `tests/check_reference.py`: the course's sample tests (`tests/reference/`,
  three programs per lab). Every `# RUN:` line of every program must print
  exactly the reference simulator's output in `expected/`, byte for byte,
  and the lab 1 programs must give the course's cycle counts and output.
* `tests/run_tests.py`: every program in `tests/`, `tests/programs/` and
  `docs/examples/`, under the single-cycle model and 21 pipeline
  configurations (hazard units x predictors, the labs' own command lines,
  multi-cycle units, the 1-cycle mispredict of sheets 2 and 3). Each run must
  give the registers, memory, output and `fcsr` written in the program's
  `@expect` comments, all runs must agree, and `cycles = retired + stalls +
  flushes + 4` must hold.
* `tests/check_repl.py`: debugger sessions (breakpoints, stepping) stop in
  the same state in every model.
* `tests/check_cli.py`: the lab sheets' commands and their figures.

One lab's sample tests, one program, or a quicker run:

```bash
python3 tests/check_reference.py lab3 -v        # one lab, showing any difference
python3 tests/run_tests.py tests/t1_fp_arith.s  # one file, all configurations
python3 tests/run_tests.py --quick              # 3 configurations instead of all
```

The course's harness runs each program as `tests/NAME.s` from the lab
folder (the path appears in the first output line), with the options of
its `# RUN:` lines. To do the same by hand:

```bash
mkdir -p /tmp/lab/tests && cp tests/reference/lab3_hazards/h1_broad.s /tmp/lab/tests/
(cd /tmp/lab && ~/path/to/rvsim tests/h1_broad.s --batch --hazard stall) \
  | diff - tests/reference/lab3_hazards/expected/h1_broad.stall.out && echo SAME
```

### For the evaluators

One `./rvsim` is every lab's simulator (section 3), so the course's tests
can be run either way:

* **The course's recipe works as written.** Copy a lab's programs into
  `tests/` and its goldens into `tests/expected/`, then `make test`:
  ```bash
  cp sample_tests/lab3_hazards/*.s         tests/
  cp sample_tests/lab3_hazards/expected/*  tests/expected/
  make && make test      # ... 12/12 golden runs in tests matched the course's goldens
  ```
  `make test` runs every `tests/*.s`, then compares each program's
  `# RUN:` lines with its goldens and fails on any difference.
* **Or copy `rvsim` into a lab folder** of the course's own layout and run
  its `tests/run_tests.sh`: the output is the reference's, byte for byte.

Optional, slower checks:

```bash
python3 tests/check_rars.py   # compare final states with RARS 1.6 (needs Java + RARS)
make fuzz                     # 200 random programs under every configuration
```

## 7. If something goes wrong in the lab

| Symptom | What to do |
|---------|------------|
| `./rvsim: No such file` | run `make` first |
| it sits there doing nothing | the program is reading input: type it, or pipe it (`echo 5 \| ./rvsim ...`); `--batch` without input reads end-of-file |
| `(sim)` prompt appears | you ran without `--batch`: that is the debugger; `quit` leaves |
| `assembly error (line N): ...` | the message names the problem; the assembler accepts RARS syntax |
| `status = RUNNING` at the end | the program hit `--max-cycles` (an infinite loop?); raise it with `--max-cycles 10000000` |
| plain `--batch` shows no pipeline block | the program is not hazard-free, so it ran single-cycle (lab 1); use `--lab 5` (or `--hazard forward`) for the pipeline |
| wrong values with `--hazard none` | expected: that pipeline has no hazard handling, as in the reference |
| a test fails after an edit | `python3 tests/run_tests.py FILE -v` or `python3 tests/check_reference.py -v` shows each difference |
| `python3: not found` | the simulator itself does not need Python; only the test scripts do |
