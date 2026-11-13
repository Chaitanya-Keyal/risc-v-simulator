# Demo script

Everything runs from the repository root on any Linux machine with `gcc` and
`make`. About 10 minutes for all parts; each part stands on its own.

```bash
make clean && make          # no warnings
make check                  # all programs pass x 22 configurations, 14/14 debugger sessions, 6/6 CLI checks,
                            # 88/88 runs match the reference implementation's goldens
```

## 1 - Simulator basics

```bash
./rvsim tests/sample1_sum_loop.s --batch --single-cycle
```

The handout's sample on the single-cycle model (the reference): prints 55,
`status = ECALL_EXIT   cycles = 53`. This output is byte-for-byte what the
original simulator prints (its code is the first commit: build it with `git
worktree add /tmp/base 77083ab && make -C /tmp/base` to compare). Plain
`--batch` (lab 1's command) prints exactly the same: it is lab 2's
pipeline, but this program is not hazard-free, so the single-cycle run is
shown (section 2).

```bash
./rvsim tests/programs/calls/factorial.s --batch | grep -E 's0 |status'
```

Recursive factorial: `s0 = 0x00375f00` (10! = 3628800). `sp` starts at 0, as
in the handout; the pushes land in the stack segment at the top of the
address space.

```bash
./rvsim tests/programs/syscalls/print_formats.s --batch | head -4
./rvsim tests/programs/errors/illegal_word.s --batch | grep -A1 status
```

RARS-style syscalls (hex, binary, unsigned), then a fault: `status =
ILLEGAL_INSTRUCTION`, "unknown instruction 0xffffffff at pc=0x00000004".

Open `core/isa_registry.h` (the entry struct), one table in
`isa/rv32i_base.c`, and `execute_cycle()` in `core/executor.c`.

## 2 - Pipeline (simulator lab sheet 2)

```bash
./rvsim tests/sample1_sum_loop.s --batch --single-cycle > ref.txt
./rvsim tests/sample1_sum_loop.s --pipeline > pipe.txt
diff <(grep '^x' ref.txt) <(grep '^x' pipe.txt) && echo MATCH
tail -1 pipe.txt
```

The lab sheet's own verification: the registers match, and the last line is
the sheet's reference figures, `pipeline: mode=stall cycles=108 retired=53
stalls=40 flushes=11 CPI=2.038 ...`, with 108 = 53 + 40 + 11 + 4 (labs.md
explains where each stall and flush comes from).

```bash
./rvsim tests/reference/lab2_pipeline/p1_broad.s --batch | sed -n '/^status/,$p'
./rvsim tests/sample1_sum_loop.s --batch --lab 2 | head -3
```

The options pick the lab (`pick_lab()` in `main.c`): plain `--batch` is lab
2's pipeline, with no hazard handling and 2-cycle redirects. The course's
lab 2 program is written for it (113 cycles, `pipeline = 5-stage, no hazard
handling`, retired, CPI, redirects, squashed: the reference's block). The
handout's sample is not: forced onto it with `--lab 2`, its loop and its
`ecall`s read stale registers, so it prints 0 instead of 55 and runs off
its end (`ILLEGAL_INSTRUCTION`). That is why plain `--batch` first runs the program
on lab 2's pipeline with its output held back and, if any instruction
computed with a stale operand, shows a single-cycle run instead. `--hazard X`
alone is lab 3, `--predictor` or an FP program lab 5 (`forward`, `2bit`),
and `--lab N` says it outright.

```bash
./rvsim docs/examples/no_hazards.s --pipeline --diagram | sed -n '/pipeline diagram/,$p'
./rvsim docs/examples/pipeline_basics.s --batch --lab 5 --diagram | sed -n '/pipeline diagram/,$p'
```

The classic chart: the sheet's ideal pipeline (7 instructions in 7 + 4 = 11
cycles), then lab 5's pipeline (forwarding) with a load-use stall: `addi
t4, t3, 1` shows `ID ID`, 10 instructions in 15 cycles (`la` is `lui` +
`addi`, as the reference assembles it). Without `--lab 5`, plain `--batch`
would only warn that `--diagram` needs the pipeline model: this program is
not hazard-free, so it runs on the single-cycle model.

```bash
./rvsim tests/sample1_sum_loop.s --hazard stall
```

The debugger runs lab 5's pipeline by default; `--hazard stall` alone makes
it lab 3's stalling pipeline (no prediction). In the debugger: `step 7`,
then `pipe` shows IF, ID, MEM and WB busy and a bubble in EX: the `beq` in
ID waits for the `addi t0, t0, 1` in MEM. In the next cycle it goes on,
with the `addi` in WB: the register file is written in the first half of
the cycle, so a back-to-back dependence costs 2 stall cycles (lab sheets 2
and 3's 3-latch rule, which `--pipeline` keeps, also waits for WB). `regs`
shows `pc = 0x0000000c`: only three instructions have committed, while IF is
already at `0x14`. Then `break 0x14`, `run`, `regs`, `stats`, `quit`: the
stop shows `t0 = 1`, `t1 = 0`, the state the single-cycle model has before
`0x14` in the first loop iteration, because ID holds the instruction at a
breakpoint until everything older has committed; `stats` is lab 3's block
(`hazard unit 'stall'`, retired, CPI, stalls, forwards, redirects,
squashed).

```bash
./rvsim docs/examples/precise_fault.s --batch --latency hp | grep -E 'ft1 =|status|->|pc ='
./rvsim docs/examples/precise_fault.s --batch --single-cycle | grep -E 'ft1 =|status|->|pc ='
```

With Hennessy & Patterson's units (`--latency hp`), a load faults while an
older `fsqrt` is still in the 25-cycle divider: both models stop at `pc =
0x00000014` with `MEM_FAULT` and `ft1 =0x40400000` (3.0), after 34 and 6
cycles. (An FP program picks lab 5 by itself.)

Open `pipeline_cycle()` in `pipeline/pipeline_stages.c` (the five stages in
reverse order) and `PipeSlot` in `pipeline/pipeline_state.h`.

## 3 - Hazard detection and forwarding (simulator lab sheet 3)

```bash
for f in tests/micro.s tests/sample4_data_hazards.s; do
  ./rvsim $f --pipeline | tail -1; ./rvsim $f --pipeline-forward | tail -1
done
./rvsim tests/micro.s --pipeline-forward --diagram | sed -n '/pipeline diagram/,$p'
```

The sheet's figures: `micro.s` 15 cycles with stalling, 9 with forwarding
(`fwd_ex=2 fwd_mem=1`); `sample4` 69 against 36 cycles, its 2 remaining
stalls both load-use (`load_use=2`), and it prints 36 either way.

```bash
./rvsim docs/examples/pipeline_basics.s --pipeline --trace | sed -n '8,13p'
./rvsim docs/examples/pipeline_basics.s --pipeline-forward --trace | sed -n '8,12p'
```

Without forwarding, `add t2, t0, t1` (at `0x14`) waits three cycles (`ID
stall: raw`, the lab sheet's 3-latch rule) and the program takes 26 cycles;
with forwarding only the load-use stall is left (15 cycles). Lab 3's
`--batch --hazard stall` (the reference's timing) waits two cycles there,
24 cycles in all, since a producer in WB has already written the register
file.

```bash
./rvsim docs/examples/waw_structural.s --batch --latency hp --trace | sed -n '11,12p;30,38p'
```

Only with multi-cycle units (`--latency hp`; by default every unit takes 1
cycle and this program runs without a stall): `stall: waw` (the `fadd` may
not overtake the `fdiv` writing `ft2`), then `stall: structural` (the
divider is not pipelined), then two `fmul`s in the multiplier at once
(`units: fdiv.s, fmul.s, fmul.s`).

```bash
for h in stall forward; do ./rvsim tests/programs/algorithms/matmul_int.s --batch --hazard $h | grep '^CPI'; done
```

`--hazard` alone is lab 3 (no prediction: every taken branch and jump
costs 2 cycles): CPI 2.583 without forwarding, 1.202 with it. Add
`--predictor 2bit` (lab 5) for 2.496 and 1.115, and `--latency hp` as well
for 2.820 and 1.438, where `mul` takes 7 cycles.

Open `forwarding_forward()` and `forwarding_check()` in
`pipeline/hazard_forwarding.c` (the textbook conditions), and
`hazard_check_common()` in `pipeline/hazard_common.c`.

## 4 - Branch prediction (simulator lab sheet 4)

```bash
./rvsim tests/t1_counted_loop.s --batch --lab 4 | sed -n '/^status/,$p'
for bp in not-taken btfn 1bit 2bit; do printf '%-10s' $bp; ./rvsim tests/t1_counted_loop.s --batch --predictor $bp | grep -oE 'cycles = [0-9]+|^mispredicts += [0-9]+' | tr -s ' \n' ' '; echo; done
```

The sheet's counted loop (37 instructions) on lab 4's pipeline (`forward`,
`2bit`; plain `--batch` would be lab 2, here the single-cycle model): the
status line with the cycles, then the reference's statistics block (no
`cycles` line; `--stats` adds it with the details). Then the sheet's table:
not-taken 59 cycles (9 mispredicts), btfn 43 (1), 1bit 45 (2), 2bit 45 (2). Each
mispredict costs 2 cycles: 59 = 37 + 4 + 2 x 9.

```bash
./rvsim tests/t1_counted_loop.s --batch --lab 4 --trace | sed -n '8,9p'
./rvsim docs/examples/hazards.s --batch --diagram | grep squashed
```

The sheet's trace: in cycle 7 the `bne` in EX finds the guess wrong, the
instructions in IF and ID are squashed (`IF squashed, ID squashed`) and the
target is fetched in cycle 8. In the diagram, the two instructions fetched
behind each mispredicted `bne` end in `squashed`. `--pipeline` and
`--pipeline-forward` keep lab sheets 2 and 3's 1-cycle redirect (only ID
squashed), as does `--mispredict-penalty 1`.

```bash
for bp in not-taken btfn 1bit 2bit gshare; do printf '%-10s' $bp; ./rvsim tests/programs/branches/patterns.s --batch --predictor $bp | grep -o 'accuracy .*'; done
```

28.6%, 48.2%, 43.2%, 60.4%, 75.6%: gshare learns the periodic patterns from
history.

```bash
./rvsim tests/programs/calls/fibonacci.s --batch --lab 4 | grep -E '^(jal|jalr|redirects) '
./rvsim tests/programs/calls/fibonacci.s --batch --predictor static-nt | grep -E '^(jal|jalr|redirects) '
```

`jal` is redirected in IF for free (pre-decode), but every `ret` (a `jalr`)
redirects: its target is in a register, so fetch can only guess pc + 4
(2150 `jalr`, 3224 redirects with the mispredicts). With `static-nt` (no
BTB, lab sheets 2 and 3, and lab 3's pipeline) the 2150 `call`s redirect
too (5376).

Open `predict_next()` and `resolve_control()` in
`pipeline/pipeline_stages.c` and `branch_predictor_gshare.c`.

## 5 - FP operations unit (simulator lab sheet 5)

The sheet's four programs first (rebuilt from the sheet). An FP program
picks lab 5 by itself, so `--hazard` here keeps the `2bit` predictor:

```bash
for f in tests/t1_fp_arith.s tests/t2_conversions.s tests/t3_special_values.s tests/t4_fp_program.s; do
  echo "== $f"
  ./rvsim $f --batch | grep -E '^status|^stalls |^forwards'          # forward unit
  ./rvsim $f --batch --hazard stall | grep -E '^status|^stalls '      # interlock
done
./rvsim tests/t4_fp_program.s --batch | head -2     # prints 12000014141000
```

41/1/12 and 52/12, 113/0/48 and 144/31, 76/0/8 and 83/7, 159/14/65 and
228/83. With forwarding the cycles and stalls are the sheet's; `forwards` is
higher because `ecall` reads `a7` and `a0` through the forwarding unit, as
in the reference implementation, and the stall unit stalls less than the
sheet's 3-latch rule because a producer in WB no longer counts (the
reference's timing, which its sample tests pin down; see section 6). FP
code is chains of dependent instructions, so forwarding saves more here
(228 -> 159 on `t4`) than on most integer programs. Then the details:

```bash
./rvsim tests/programs/fp/special_values.s --batch --single-cycle | sed -n '/fp registers/,$p'
./rvsim tests/programs/syscalls/print_float.s --batch | head -9
```

The FP registers (their bits; the debugger's `fregs` also prints them as
numbers) come between the x registers and `pc`, under the reference's
header and with its `fcsr` line (`fcsr =0x00000000  (frm=0  flags: none)`).
Then floats printed exactly as RARS prints them (`1.0E7`, `3.1415927`).

```bash
./rvsim tests/programs/fp/flags_accrual.s --batch --stats | grep -E '^fcsr|^status|^stall kinds'
./rvsim tests/programs/errors/fcsr_rollback.s --batch | grep -E '^status|^fcsr'
```

`fcsr` lives in EX: `fsflags`/`frflags` around FP operations cost no stall
(33 cycles, `serialize 0`, `flags: DZ UF`; when CSR instructions were
serializing this took 57 cycles with 24 `serialize` stalls). Then a load faults with an
`fdiv.s` by zero behind it that already raised DZ in EX: the fault puts
`fcsr` back, so it ends `flags: none`, as in the single-cycle model.

```bash
./rvsim docs/examples/waw_structural.s --batch --latency hp --diagram | sed -n '/pipeline diagram/,$p'
for o in "" "--latency hp" "--latency hp --latency div=5"; do ./rvsim tests/programs/hazards/long_latency.s --batch $o | grep '^CPI'; done
```

The extension beyond the sheet: Hennessy & Patterson's FP units in the chart
(`EX` repeated 4, 7 or 25 times), and CPI 1.095 with the sheet's 1-cycle
units, 7.143 with H&P's, 2.452 with a 5-cycle divider.

Open `fp_arith()` and `round_ties_away()` in `isa/rv32f.c`, `exec_execute()`
in `core/exec.c` and `rollback_fcsr()` in `pipeline/pipeline_stages.c`, then
`functional_units_default()` in `pipeline/functional_units.c`.

## 6 - The course's sample tests

```bash
python3 tests/check_reference.py
./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --hazard forward | sed -n '2p;/^status/,$p'
./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --hazard none | sed -n 2p
```

`tests/reference/` holds the course's sample tests: three programs per lab
and the reference implementation's complete output for each of their 41
runs. All 88 runs (each also with `--lab N`, plus the lab 1 programs'
oracle cycles and output) match byte for byte. `h3_kernel` prints 1939 with
forwarding (461 cycles, lab 3's block: no predictor, 50 redirects); with
`--hazard none` the sort reads stale values and prints 510791112, which is
the reference's golden too.

## If asked to change something live

See [modifications.md](modifications.md). After editing a C file, `make`
rebuilds only what changed; `make check` confirms nothing broke.
