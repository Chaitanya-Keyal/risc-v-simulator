# Demo script

Everything runs from the repository root on any Linux machine with `gcc` and
`make`. About 10 minutes for all parts; each part stands on its own.

```bash
make clean && make          # no warnings
make check                  # 153/153 programs x 15 configurations, 14/14 debugger sessions, 3/3 CLI checks
```

## 1 - Simulator basics

```bash
./rvsim tests/sample1_sum_loop.s --batch
```

The handout's sample: prints 55, `status = ECALL_EXIT   cycles = 53`. This
output is byte-for-byte what the original simulator prints (its code is the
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
ILLEGAL_INSTRUCTION`, "unknown instruction 0xffffffff at pc=0x00000008".

Open `core/isa_registry.h` (the entry struct), one table in
`isa/rv32i_base.c`, and `execute_cycle()` in `core/executor.c`.

## 2 - Pipeline (simulator lab sheet 2)

```bash
./rvsim tests/sample1_sum_loop.s --batch > ref.txt
./rvsim tests/sample1_sum_loop.s --pipeline > pipe.txt
diff <(grep '^x' ref.txt) <(grep '^x' pipe.txt) && echo MATCH
grep -E 'retired|stalls' pipe.txt
```

The lab sheet's own verification: the registers match, and the last line is
the sheet's reference figures, `pipeline: mode=stall cycles=108 retired=53
stalls=40 flushes=11 CPI=2.038 ...`, with 108 = 53 + 40 + 11 + 4 (labs.md
explains where each stall and flush comes from).

```bash
./rvsim docs/examples/no_hazards.s --pipeline --diagram | sed -n '/pipeline diagram/,$p'
./rvsim docs/examples/pipeline_basics.s --pipeline --hazard forwarding --bp 2bit --diagram | sed -n '/pipeline diagram/,$p'
```

The classic chart: the sheet's ideal pipeline (7 instructions in 7 + 4 = 11
cycles), then with forwarding a load-use stall: `addi t4, t3, 1` shows `ID
ID`, 11 instructions in 16 cycles.

```bash
./rvsim tests/sample1_sum_loop.s --model pipeline
```

In the debugger: `step 6`, then `pipe` shows IF, ID, MEM and WB busy and a
bubble in EX: the `addi t0` in ID waits for the `addi t0, zero, 0` in WB (the
3-latch rule). `regs` shows `pc = 0x00000008`: only two instructions have
committed, while IF is already at `0x10`. Then `break 0x14`, `run`, `regs`,
`stats`, `quit`: the stop shows `t0 = 1`, `t1 = 0`, the state the
single-cycle model has before `0x14` in the first loop iteration, because ID
holds the instruction at a breakpoint until everything older has committed.

```bash
./rvsim docs/examples/precise_fault.s --pipeline --hazard forwarding --bp 2bit | grep -E 'ft1 =|status|->|pc ='
./rvsim docs/examples/precise_fault.s --batch | grep -E 'ft1 =|status|->|pc ='
```

A load faults while an older `fsqrt` is still in the divider: both models stop
at `pc = 0x00000018` with `MEM_FAULT` and `ft1 = 3.0`, after 35 and 7 cycles.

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
./rvsim docs/examples/pipeline_basics.s --pipeline --hazard forwarding --bp 2bit --trace | sed -n '8,12p'
```

Without forwarding, `add t2, t0, t1` waits three cycles (`stall: raw`, the
lab sheet's 3-latch rule) and the program takes 30 cycles; with forwarding
only the load-use stall is left (16 cycles).

```bash
./rvsim docs/examples/waw_structural.s --pipeline --hazard forwarding --bp 2bit --trace | sed -n '13,15p;35,39p'
```

`stall: waw` (the `fadd` may not overtake the `fdiv` writing `ft2`), then
`stall: structural` (the divider is not pipelined), then two `fmul`s in the
multiplier at once.

```bash
for h in naive forwarding; do ./rvsim tests/programs/algorithms/matmul_int.s --pipeline --bp 2bit --hazard $h | grep CPI; done
```

CPI 3.54 without forwarding, 1.40 with it.

Open `forwarding_forward()` and `forwarding_check()` in
`pipeline/hazard_forwarding.c` (the textbook conditions), and
`hazard_check_common()` in `pipeline/hazard_common.c`.

## 4 - Branch predictor

```bash
for bp in static-nt 1bit 2bit gshare; do printf '%-10s' $bp; ./rvsim tests/programs/branches/patterns.s --pipeline --hazard forwarding --bp $bp | grep -o 'accuracy = .*'; done
```

28.6%, 43.2%, 60.4%, 86.8%: gshare learns the periodic patterns from
history.

```bash
./rvsim docs/examples/hazards.s --pipeline --hazard forwarding --bp 2bit --diagram | grep squashed
```

The instruction fetched behind a mispredicted branch is squashed, and IF
fetches the right one in the same cycle: 1 cycle lost each time (one flush).

```bash
./rvsim tests/programs/calls/fibonacci.s --pipeline --hazard forwarding --bp 2bit | grep jumps
./rvsim tests/programs/calls/fibonacci.s --pipeline | grep jumps
```

With a predictor, every `ret` (a `jalr`) mispredicts: its target is in a
register, so fetch can only guess pc + 4 (2150 of 4300 jumps). Without one
(the default `static-nt`, no BTB), the `call`s mispredict too (4300).

Open `predict_next()` and `resolve_control()` in
`pipeline/pipeline_stages.c` and `branch_predictor_gshare.c`.

## 5 - FP operations unit

```bash
./rvsim tests/programs/fp/special_values.s --batch | sed -n '/fp registers/,$p' | head -14
./rvsim tests/programs/syscalls/print_float.s --batch | head -9
```

FP registers with their bits and values, `fcsr` with the flags, and floats
printed exactly as RARS prints them (`1.0E7`, `3.1415927`).

```bash
./rvsim docs/examples/waw_structural.s --pipeline --hazard forwarding --bp 2bit --diagram | sed -n '/pipeline diagram/,$p'
./rvsim tests/programs/hazards/long_latency.s --pipeline --hazard forwarding --bp 2bit | grep CPI
./rvsim tests/programs/hazards/long_latency.s --batch --latency div=5 | grep CPI
```

The FP units in the chart (`EX` repeated 4, 7 or 25 times), and the effect of
a faster divider on CPI.

Open `fp_arith()` and `round_ties_away()` in `isa/rv32f.c`, then
`functional_units_default()` in `pipeline/functional_units.c`.

## If asked to change something live

See [modifications.md](modifications.md). After editing a C file, `make`
rebuilds only what changed; `make check` confirms nothing broke.
