# Running the simulator: demo and tests

Everything needed to build, run and check the simulator, in the order you
would do it in the lab. Every number below is printed by the simulator itself
and checked by `make check`.

## 1. What you need

| For | Needs |
|-----|-------|
| building and running | a C compiler (`gcc` or `clang`) and `make` |
| the test suite (`make check`) | `python3` (3.8 or newer), no packages |
| the RARS cross-check (optional) | Java and RARS 1.6 (`tests/check_rars.py` says where it looks) |

## 2. Build

```bash
make            # builds ./rvsim; no warnings
make clean && make   # if anything looks stale
```

## 3. Run a program

```bash
./rvsim prog.s --batch                  # the pipeline (forwarding, 2-bit predictor), then the final state
./rvsim prog.s --batch --single-cycle   # the reference: one instruction per cycle
./rvsim prog.s                          # interactive debugger (type help)
echo 5 | ./rvsim prog.s --batch         # a program that reads input
```

A `--batch` run prints, in order:
* `assembled 'prog.s' ok. entry point = 0x...`, then anything the program
  prints;
* the integer registers (`x0 /zero=0x00000000 ...`), `pc = ...` and
  `status = ECALL_EXIT   cycles = N` (or the fault, with its message);
* the FP registers and `fcsr =0x00000001 (frm=0 flags: NX)`, if the program
  used floating point;
* with the pipeline, the statistics block (`retired`, `cycles`, `CPI`,
  `stalls`, `forwards`, `branches`, `mispredicts`, `jal`, `jalr`,
  `redirects`, ...) and last the one-line summary
  `pipeline: mode=forward cycles=... retired=... stalls=... flushes=...`.

The options you are likely to need:

| Option | What it does |
|--------|--------------|
| `--single-cycle` | the single-cycle reference model ("the oracle") |
| `--pipeline` | lab sheet 2's pipeline: stall on every hazard, no prediction |
| `--pipeline-forward` | lab sheet 3's: forwarding and load-use detection, no prediction |
| `--hazard stall\|forward` | the hazard unit (default `forward`) |
| `--predictor not-taken\|btfn\|1bit\|2bit` | the branch predictor (default `2bit`; also `static-nt`, `static-t`, `gshare`) |
| `--trace` | one line per cycle: what each stage holds |
| `--diagram` | the instruction x cycle chart of the first 32 instructions |
| `--stats` | statistics for the single-cycle model too |
| `--latency hp` | multi-cycle FP/M units (4/7/25 cycles) instead of 1 cycle |
| `--max-cycles N` | stop after N instructions (default 1,000,000) |
| `--dump-mem ADDR LEN` | print a memory range at the end |

Debugger commands: `step [n]` (cycles), `run`, `break <addr>`,
`clearbreak <addr>`, `regs`, `fregs`, `mem <addr> <len>`, `stats`, `pipe`
(what each stage holds), `status`, `quit`.

## 4. The demo, lab by lab

Each block is a lab sheet's own check, with the figures the sheet gives.

**Simulator basics (the handout)**
```bash
./rvsim tests/sample1_sum_loop.s --batch --single-cycle   # 53 instructions, 53 cycles
./rvsim tests/sample1_sum_loop.s                          # then: break 0x10, run, regs, step, quit
```

**Lab sheet 2 - the pipeline (stalling)**
```bash
./rvsim tests/sample1_sum_loop.s --pipeline | tail -1
# pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038 ...
./rvsim docs/examples/no_hazards.s --pipeline --diagram   # the ideal pipeline chart
```

**Lab sheet 3 - forwarding and the hazard detection unit**
```bash
./rvsim tests/micro.s --pipeline | tail -1           # cycles=15 stalls=6
./rvsim tests/micro.s --pipeline-forward | tail -1   # cycles=9 stalls=0 fwd_ex=2 fwd_mem=1
./rvsim tests/micro.s --pipeline-forward --diagram
./rvsim tests/sample4_data_hazards.s --pipeline-forward | tail -1   # cycles=36 stalls=2 load_use=2
```

**Lab sheet 4 - branch prediction**
```bash
for p in not-taken btfn 1bit 2bit; do
  ./rvsim tests/t1_counted_loop.s --batch --predictor $p | grep -E '^status|^mispredicts'
done                                   # 59/9, 43/1, 45/2, 45/2
./rvsim tests/t1_counted_loop.s --batch --trace | grep -E '^.cycle (7|8|11|12|13)\]'
./rvsim tests/t4_calls.s --batch | grep -E '^jal|^redirects'   # 33 jal free, 18 jalr cost 2 each
```

**Lab sheet 5 - floating point**
```bash
./rvsim tests/t1_fp_arith.s --batch | grep -E '^status|^stalls |^forwards|^fcsr'
# 41 cycles, 1 stall (the flw -> fmul.s load-use), 11 forwards, fcsr =0x00000001 (frm=0 flags: NX)
./rvsim tests/t1_fp_arith.s --batch --hazard stall | grep -E '^status|^stalls '   # 56, 16
./rvsim tests/t4_fp_program.s --batch                  # prints 12000014141000; 159 cycles
./rvsim tests/t4_fp_program.s --batch --hazard stall | grep '^status'   # 261 cycles
./rvsim tests/t3_special_values.s --batch | sed -n '/^f0 /,/^fcsr/p'   # the special values
```

`docs/notes/demo.md` is a longer script with explanations, and
`docs/notes/labs.md` has every sheet's tables next to our figures.

## 5. Running the tests

```bash
make check
```

About 10 seconds. It must end with these three lines, all passing (the
counts grow as tests are added):

```
167/167 programs passed under 19 configurations each
14/14 debugger sessions matched the single-cycle model under 18 pipeline configurations
6/6 command-line checks passed
```

What that covers:
* `tests/run_tests.py`: every program in `tests/`, `tests/programs/` and
  `docs/examples/`, under the single-cycle model and 18 pipeline
  configurations (both hazard units x 7 predictors, multi-cycle units, the
  1-cycle mispredict of sheets 2 and 3). Each run must give the registers,
  memory, output and `fcsr` written in the program's `@expect` comments, all
  runs must agree with each other, and `cycles = retired + stalls + flushes
  + 4` must hold.
* `tests/check_repl.py`: debugger sessions (breakpoints, stepping) stop in
  the same state in every model.
* `tests/check_cli.py`: the lab sheets' commands and every figure in their
  tables (sheets 2 to 5).

One program, or a quicker run:

```bash
python3 tests/run_tests.py tests/t1_fp_arith.s     # one file, all configurations
python3 tests/run_tests.py --quick                 # 3 configurations instead of 19
python3 tests/run_tests.py -v                      # list every program
```

The lab sheets' own verification loops also work as written, for example
sheet 5's:

```bash
for f in tests/*.s; do
  ./rvsim $f --batch --single-cycle > ref.txt
  ./rvsim $f --batch               > got.txt
  diff <(grep -E '^(x|f)' ref.txt) <(grep -E '^(x|f)' got.txt) >/dev/null \
     && echo "$f MATCH" || echo "$f MISMATCH"
done
```

(Our `make test` is the handout's smoke test, which only runs each
`tests/*.s`; the sheets' `make test` corresponds to our `make check`.)

Optional, slower checks:

```bash
python3 tests/check_rars.py   # compare final states with RARS 1.6 (needs Java + RARS)
make fuzz                     # 200 random programs under every configuration
```

## 6. If something goes wrong in the lab

| Symptom | What to do |
|---------|------------|
| `./rvsim: No such file` | run `make` first |
| it sits there doing nothing | the program is reading input: type it, or pipe it (`echo 5 \| ./rvsim ...`); `--batch` without input reads end-of-file |
| `(sim)` prompt appears | you ran without `--batch`: that is the debugger; `quit` leaves |
| `assembly error (line N): ...` | the message names the problem; the assembler accepts RARS syntax |
| `status = RUNNING` at the end | the program hit `--max-cycles` (an infinite loop?); raise it with `--max-cycles 10000000` |
| a test fails after an edit | `python3 tests/run_tests.py FILE -v` shows each difference |
| `python3: not found` | the simulator itself does not need Python; only the test scripts do |
