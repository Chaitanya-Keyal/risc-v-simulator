# Demo script

Everything runs from the repository root on any Linux machine with `gcc` and
`make`. About 10 minutes for all parts; each part stands on its own.

```bash
make clean && make          # no warnings
make check                  # 160/160 programs x 19 configurations, 14/14 debugger sessions, 5/5 CLI checks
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
./rvsim docs/examples/precise_fault.s --batch | grep -E 'ft1 =|status|->|pc ='
./rvsim docs/examples/precise_fault.s --batch --single-cycle | grep -E 'ft1 =|status|->|pc ='
```

A load faults while an older `fsqrt` is still in the divider: both models stop
at `pc = 0x00000014` with `MEM_FAULT` and `ft1 = 3.0`, after 34 and 6 cycles.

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
./rvsim docs/examples/waw_structural.s --batch --trace | sed -n '11,12p;30,38p'
```

`stall: waw` (the `fadd` may not overtake the `fdiv` writing `ft2`), then
`stall: structural` (the divider is not pipelined), then two `fmul`s in the
multiplier at once (`units: fdiv.s, fmul.s, fmul.s`).

```bash
for h in stall forward; do ./rvsim tests/programs/algorithms/matmul_int.s --batch --hazard $h | grep '^CPI'; done
```

CPI 3.54 without forwarding, 1.44 with it (2bit, 2-cycle mispredicts).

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

## 5 - FP operations unit

```bash
./rvsim tests/programs/fp/special_values.s --batch --single-cycle | sed -n '/fp registers/,$p'
./rvsim tests/programs/syscalls/print_float.s --batch | head -9
```

FP registers with their bits and values, `fcsr` with the flags, and floats
printed exactly as RARS prints them (`1.0E7`, `3.1415927`).

```bash
./rvsim docs/examples/waw_structural.s --batch --diagram | sed -n '/pipeline diagram/,$p'
./rvsim tests/programs/hazards/long_latency.s --batch | grep '^CPI'
./rvsim tests/programs/hazards/long_latency.s --batch --latency div=5 | grep '^CPI'
```

The FP units in the chart (`EX` repeated 4, 7 or 25 times), and the effect of
a faster divider on CPI (7.143, then 2.452).

Open `fp_arith()` and `round_ties_away()` in `isa/rv32f.c`, then
`functional_units_default()` in `pipeline/functional_units.c`.

## If asked to change something live

See [modifications.md](modifications.md). After editing a C file, `make`
rebuilds only what changed; `make check` confirms nothing broke.
