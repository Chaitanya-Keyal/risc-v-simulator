# Demo script

Everything runs from the repository root on any Linux machine with `gcc` and
`make`. About 10 minutes for all parts; each part stands on its own.

```bash
make clean && make          # no warnings
make check                  # 167/167 programs x 22 configurations, 14/14 debugger sessions, 7/7 CLI checks,
                            # 67/67 runs match the reference implementation's goldens,
                            # 42/42 runs get full marks from the course's evaluator
```

## 1 - Simulator basics

```bash
./rvsim tests/sample1_sum_loop.s --batch --single-cycle
```

The handout's sample on the single-cycle model (the reference): prints 55,
`status = ECALL_EXIT   cycles = 53`. This output is byte-for-byte what the
original simulator prints (its code is the first commit: build it with `git
worktree add /tmp/base 77083ab && make -C /tmp/base` to compare). `--lab
1` prints exactly the same. Plain `--batch` is the finished pipeline
(`forward`, `2bit`): the same registers and 55, in 59 cycles, with the
statistics block after the status line.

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
./rvsim tests/reference/lab2_pipeline/p1_broad.s --batch --lab 2 | sed -n '/^status/,$p'
./rvsim tests/sample1_sum_loop.s --batch --lab 2 | head -3
```

Every option is independent and the defaults are the finished pipeline's
(`--hazard forward --predictor 2bit`); `--lab N` (`apply_lab()` in
`main.c`) only reproduces a lab's reference for its sample tests. `--lab 2`
is lab 2's pipeline, with no hazard handling and 2-cycle redirects. The
course's lab 2 program is written for it (113 cycles, `pipeline = 5-stage,
no hazard handling`, retired, CPI, redirects, squashed: the reference's
block). The handout's sample is not: its loop and its `ecall`s read stale
registers, so it prints 0 instead of 55 and runs off its end
(`ILLEGAL_INSTRUCTION`).

```bash
./rvsim docs/examples/no_hazards.s --pipeline --diagram | sed -n '/pipeline diagram/,$p'
./rvsim docs/examples/pipeline_basics.s --batch --diagram | sed -n '/pipeline diagram/,$p'
```

The classic chart: the sheet's ideal pipeline (7 instructions in 7 + 4 = 11
cycles), then the default pipeline (forwarding) with a load-use stall:
`addi t4, t3, 1` shows `ID ID`, 10 instructions in 15 cycles (`la` is
`lui` + `addi`, as the reference assembles it).

```bash
./rvsim tests/sample1_sum_loop.s --lab 3 --hazard stall
```

The debugger runs the default pipeline (`forward`, `2bit`); `--lab 3
--hazard stall` makes it lab 3's stalling pipeline (no prediction). In the
debugger: `step 7`,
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
./rvsim docs/examples/precise_fault.s --batch --latency hp --fregs | grep -E 'ft1 =|status|->|pc ='
./rvsim docs/examples/precise_fault.s --batch --single-cycle --fregs | grep -E 'ft1 =|status|->|pc ='
```

With Hennessy & Patterson's units (`--latency hp`), a load faults while an
older `fsqrt` is still in the 25-cycle divider: both models stop at `pc =
0x00000014` with `MEM_FAULT` and `ft1 =0x40400000` (3.0), after 34 and 6
cycles. The f registers are not in the reference's dump; `--fregs`
prints them after it.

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
./rvsim docs/examples/pipeline_basics.s --pipeline --trace | sed -n '10,14p'
./rvsim docs/examples/pipeline_basics.s --pipeline-forward --trace | sed -n '10,12p'
```

Each trace line is what every stage holds in that cycle (`----------` a
bubble). Without forwarding, `add t2, t0, t1` (at `0x14`) stays in ID for
cycles 10-12 while bubbles go into EX (the lab sheet's 3-latch rule) and
the program takes 26 cycles; with forwarding only the load-use stall is
left (`0x20` stays in ID in cycle 10, a bubble in EX; 15 cycles).
`--batch --hazard stall` (the reference's timing) waits two cycles there,
24 cycles in all, since a producer in WB has already written the register
file. The debugger's `step` names each stall (`stall: raw`).

```bash
printf 'step 10\npipe\nstep 23\npipe\nstep 4\npipe\nquit\n' | ./rvsim docs/examples/waw_structural.s --latency hp
```

Only with multi-cycle units (`--latency hp`; by default every unit takes 1
cycle and this program runs without a stall), in the debugger: after cycle
10 `stall: waw` (the `fadd` may not overtake the `fdiv` writing `ft2`),
after cycle 33 `stall: structural` (the divider is not pipelined), after
cycle 37 two `fmul`s in the multiplier at once (two `in mul unit` lines,
next to the `fdiv.s` in the divider).

```bash
for h in stall forward; do ./rvsim tests/programs/algorithms/matmul_int.s --batch --hazard $h | grep '^CPI'; done
```

`--hazard` alone keeps the `2bit` predictor: CPI 2.519 without
forwarding, 1.109 with it. Lab 3's pipeline (`--lab 3`, no prediction:
every taken branch and jump costs 2 cycles) gives 2.603 and 1.193, and
`--latency hp` 2.828 and 1.418, where `mul` takes 7 cycles.

Open `forwarding_forward()` and `forwarding_check()` in
`pipeline/hazard_forwarding.c` (the textbook conditions), and
`hazard_check_common()` in `pipeline/hazard_common.c`.

## 4 - Branch prediction (simulator lab sheet 4)

```bash
./rvsim tests/t1_counted_loop.s --batch | sed -n '/^status/,$p'
for bp in not-taken btfn 1bit 2bit; do printf '%-10s' $bp; ./rvsim tests/t1_counted_loop.s --batch --predictor $bp | grep -oE 'cycles = [0-9]+|^mispredicts += [0-9]+' | tr -s ' \n' ' '; echo; done
```

The sheet's counted loop (37 instructions) on lab 4's pipeline, the default
(`forward`, `2bit`): the status line with the cycles, then the reference's
statistics block (no `cycles` line; `--stats` adds it with the details).
Then the sheet's table: not-taken 59 cycles (9 mispredicts), btfn 43 (1),
1bit 45 (2), 2bit 45 (2). Each mispredict costs 2 cycles:
59 = 37 + 4 + 2 x 9.

```bash
./rvsim tests/t1_counted_loop.s --batch --trace | sed -n '8,9p'
./rvsim docs/examples/hazards.s --batch --diagram | grep squashed
```

The sheet's trace: in cycle 7 the `bne` (`0x10`) is in EX with `0x14` and
`0x18` behind it; it finds the guess wrong, so in cycle 8 IF fetches the
target `0x08` and ID and EX hold bubbles: the two instructions were squashed
(the debugger's `step 7` shows them as `squashed`). In the diagram, the two
instructions fetched behind each mispredicted `bne` end in `squashed`.
`--pipeline` and `--pipeline-forward` keep lab sheets 2 and 3's 1-cycle
redirect (only ID squashed), as does `--mispredict-penalty 1`.

```bash
for bp in not-taken btfn 1bit 2bit gshare; do printf '%-10s' $bp; ./rvsim tests/programs/branches/patterns.s --batch --predictor $bp | grep -o 'accuracy .*'; done
```

28.6%, 48.2%, 43.2%, 60.4%, 79.2%: gshare learns the periodic patterns from
history.

```bash
./rvsim tests/programs/calls/fibonacci.s --batch | grep -E '^(jal|jalr|redirects) '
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

The sheet's four programs first (rebuilt from the sheet). `--hazard`
alone keeps the `2bit` predictor:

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
./rvsim tests/programs/fp/special_values.s --batch --single-cycle --fregs | sed -n '/fp registers/,$p'
./rvsim tests/programs/syscalls/print_float.s --batch | head -9
```

The FP registers (their bits; the debugger's `fregs` also prints them as
numbers), under the reference's header and with its `fcsr` line (`fcsr
=0x00000000  (frm=0  flags: none)`). The reference ui/ the evaluator builds
with prints no f registers, so `--fregs` adds them after the dump.
Then floats printed exactly as RARS prints them (`1.0E7`, `3.1415927`).

```bash
./rvsim tests/programs/fp/flags_accrual.s --batch --stats --fregs | grep -E '^fcsr|^status|^stall kinds'
./rvsim tests/programs/errors/fcsr_rollback.s --batch --fregs | grep -E '^status|^fcsr'
./rvsim tests/programs/fp/flags_after_exit.s --batch --fregs | grep -E '^status|^fcsr'
```

`fcsr` lives in EX: `fsflags`/`frflags` around FP operations cost no stall
(35 cycles, `serialize 0`, `flags: DZ UF`; when CSR instructions were
serializing this took 24 cycles more, all `serialize` stalls). Then a load faults with an
`fdiv.s` by zero behind it that already raised DZ in EX: the fault puts
`fcsr` back, so it ends `flags: none`, as in the single-cycle model. The
exit `ecall` does the same for an `fdiv.s` by zero right behind it.

```bash
./rvsim docs/examples/waw_structural.s --batch --latency hp --diagram | sed -n '/pipeline diagram/,$p'
for o in "" "--latency hp" "--latency hp --latency div=5"; do ./rvsim tests/programs/hazards/long_latency.s --batch $o | grep '^CPI'; done
```

The extension beyond the sheet: Hennessy & Patterson's FP units in the chart
(`EX` repeated 4, 7 or 25 times), and CPI 1.085 with the sheet's 1-cycle
units, 6.426 with H&P's, 2.277 with a 5-cycle divider.

Open `fp_arith()` and `round_ties_away()` in `isa/rv32f.c`, `exec_execute()`
in `core/exec.c` and `rollback_fcsr()` in `pipeline/pipeline_stages.c`, then
`functional_units_default()` in `pipeline/functional_units.c`.

## 6 - The course's sample tests

```bash
python3 tests/check_reference.py
./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --lab 3 --hazard forward | sed -n '2p;/^status/,$p'
./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --lab 3 --hazard none | sed -n 2p
```

`tests/reference/` holds the course's sample tests: three programs per lab
and the reference implementation's complete output for each of their 41
runs. All 67 runs (labs 2 and 3 with `--lab N`, labs 4 and 5 as given and
with `--lab N`, plus the lab 1 programs' oracle cycles and output) match
byte for byte. `h3_kernel` prints 1939 with forwarding (461 cycles, lab 3's
block: no predictor, 50 redirects); with `--hazard none` the sort reads
stale values and prints 510791112, which is the reference's golden too.
Without `--lab 3` the same program runs with the `2bit` predictor (403
cycles, 21 redirects).

```bash
python3 tests/check_evaluator.py
(cd tests/evaluator && python3 evaluate.py ../.. sample.s sample.txt)
```

The final evaluation: `evaluate.py` copies the code, puts the reference
`ui/` in place of ours (ours is the same, byte for byte), runs `make`, then
`./rvsim prog.s --batch <options from # RUN:>` and grades `x1`-`x31`, `pc`
and the counters: `register state match= 100% ,counter match = 100%`.
`check_evaluator.py` grades the sample and the 41 sample-test runs the
same way (42/42). `make submission ID1=<id> ID2=<id>` builds the zip from
the last commit and runs `evaluate.py` on it.

## If asked to change something live

See [modifications.md](modifications.md). After editing a C file, `make`
rebuilds only what changed; `make check` confirms nothing broke.
