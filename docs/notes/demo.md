# Demo script

Everything runs from the repository root on any Linux machine with `gcc` and
`make`. About 10 minutes for all parts; each part stands on its own.

```bash
make clean && make          # no warnings
make check                  # all programs pass x 19 configurations, 14/14 debugger sessions, 5/5 CLI checks
```

## 1 - Simulator basics

```bash
./rvsim tests/sample1_sum_loop.s --batch --single-cycle
```

The handout's sample on the single-cycle model (the reference; plain
`--batch` is the pipeline now): prints 55, `status = ECALL_EXIT   cycles =
53`. This output is byte-for-byte what the original simulator prints (its code is the
first commit: build it with `git worktree add /tmp/base 77083ab && make -C
/tmp/base` to compare).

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
./rvsim docs/examples/no_hazards.s --pipeline --diagram | sed -n '/pipeline diagram/,$p'
./rvsim docs/examples/pipeline_basics.s --batch --diagram | sed -n '/pipeline diagram/,$p'
```

The classic chart: the sheet's ideal pipeline (7 instructions in 7 + 4 = 11
cycles), then with forwarding (the default) a load-use stall: `addi t4, t3,
1` shows `ID ID`, 10 instructions in 15 cycles.

```bash
./rvsim tests/sample1_sum_loop.s --hazard stall
```

The debugger runs the pipeline by default; `--hazard stall` is lab sheet 2's
unit. In the debugger: `step 6`, then `pipe` shows IF, ID, MEM and WB busy and a
bubble in EX: the `addi t0` in ID waits for the `addi t0, zero, 0` in WB (the
3-latch rule). `regs` shows `pc = 0x00000008`: only two instructions have
committed, while IF is already at `0x10`. Then `break 0x14`, `run`, `regs`,
`stats`, `quit`: the stop shows `t0 = 1`, `t1 = 0`, the state the
single-cycle model has before `0x14` in the first loop iteration, because ID
holds the instruction at a breakpoint until everything older has committed.

```bash
./rvsim docs/examples/precise_fault.s --batch --latency hp | grep -E 'ft1 =|status|->|pc ='
./rvsim docs/examples/precise_fault.s --batch --single-cycle | grep -E 'ft1 =|status|->|pc ='
```

With Hennessy & Patterson's units (`--latency hp`), a load faults while an
older `fsqrt` is still in the 25-cycle divider: both models stop at `pc =
0x00000014` with `MEM_FAULT` and `ft1 = 3.0`, after 34 and 6 cycles.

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
with forwarding only the load-use stall is left (15 cycles).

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

CPI 3.22 without forwarding, 1.11 with it (2bit, 2-cycle mispredicts;
3.54 and 1.44 with `--latency hp`, where `mul` takes 7 cycles).

Open `forwarding_forward()` and `forwarding_check()` in
`pipeline/hazard_forwarding.c` (the textbook conditions), and
`hazard_check_common()` in `pipeline/hazard_common.c`.

## 4 - Branch prediction (simulator lab sheet 4)

```bash
./rvsim tests/t1_counted_loop.s --batch | sed -n '/^pipeline /,$p'
for bp in not-taken btfn 1bit 2bit; do printf '%-10s' $bp; ./rvsim tests/t1_counted_loop.s --batch --predictor $bp | grep -oE '^(cycles|mispredicts) += [0-9]+' | tr -s ' \n' ' '; echo; done
```

The sheet's counted loop (37 instructions) on the default pipeline
(`forward`, `2bit`): the statistics block, then the sheet's table: not-taken
59 cycles (9 mispredicts), btfn 43 (1), 1bit 45 (2), 2bit 45 (2). Each
mispredict costs 2 cycles: 59 = 37 + 4 + 2 x 9.

```bash
./rvsim tests/t1_counted_loop.s --batch --trace | sed -n '8,9p'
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
./rvsim tests/programs/calls/fibonacci.s --batch | grep -E '^(jal|jalr|redirects) '
./rvsim tests/programs/calls/fibonacci.s --batch --predictor static-nt | grep -E '^(jal|jalr|redirects) '
```

`jal` is redirected in IF for free (pre-decode), but every `ret` (a `jalr`)
redirects: its target is in a register, so fetch can only guess pc + 4
(2150 `jalr`, 3224 redirects with the mispredicts). With `static-nt` (no
BTB, lab sheets 2 and 3) the 2150 `call`s redirect too (5376).

Open `predict_next()` and `resolve_control()` in
`pipeline/pipeline_stages.c` and `branch_predictor_gshare.c`.

## 5 - FP operations unit (simulator lab sheet 5)

The sheet's own table first (its four programs, rebuilt from the sheet):

```bash
for f in tests/t1_fp_arith.s tests/t2_conversions.s tests/t3_special_values.s tests/t4_fp_program.s; do
  echo "== $f"
  ./rvsim $f --batch | grep -E '^status|^stalls |^forwards'          # forward unit
  ./rvsim $f --batch --hazard stall | grep -E '^status|^stalls '      # interlock
done
./rvsim tests/t4_fp_program.s --batch | head -2     # prints 12000014141000
```

41/1/11 and 56/16, 113/0/47 and 167/54, 76/0/7 and 85/9, 159/14/61 and
261/116: exactly the sheet's table. FP code is chains of dependent
instructions, so forwarding saves more here (261 -> 159 on `t4`) than on any
integer program. Then the details:

```bash
./rvsim tests/programs/fp/special_values.s --batch --single-cycle | sed -n '/fp registers/,$p'
./rvsim tests/programs/syscalls/print_float.s --batch | head -9
```

FP registers with their bits and values, lab sheet 5's `fcsr` line
(`fcsr =0x00000000 (frm=0 flags: none)`), and floats printed exactly as
RARS prints them (`1.0E7`, `3.1415927`).

```bash
./rvsim tests/programs/fp/flags_accrual.s --batch | grep -E '^fcsr|^cycles|^stall kinds'
./rvsim tests/programs/errors/fcsr_rollback.s --batch | grep -E '^status|^fcsr'
```

`fcsr` lives in EX: `fsflags`/`frflags` around FP operations cost no stall
(33 cycles, `flags: DZ UF`; when CSR instructions were serializing this
took 57 cycles with 24 `serialize` stalls). Then a load faults with an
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

## If asked to change something live

See [modifications.md](modifications.md). After editing a C file, `make`
rebuilds only what changed; `make check` confirms nothing broke.
