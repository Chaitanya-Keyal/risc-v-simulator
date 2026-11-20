# The labs: what each one added, and where it is now

The simulator was built over the course's labs, one unit at a time: the
5-stage pipeline, the hazard unit, branch prediction, the M extension and
floating point. The repository is now built on the course's final base,
the Lab 5 skeleton, whose `TODO(labN)` markers say which lab each piece of
logic belongs to; this note maps every marker to the functions that fill it
here, summarises what each simulator lab sheet asked for, and says which of
the sheets' figures the simulator reproduces. It follows the final
reference design, which the course's evaluator grades: the figures of lab
sheets 4 and 5 that belong to that design are reproduced, while those of
lab sheets 2 and 3, made with earlier per-lab designs, are not.

## 1. Three numberings

The same steps carry different numbers in different places:

| subject | simulator lab sheet | skeleton's `TODO(labN)` (code folder) | course's sample tests |
|---|---|---|---|
| the single-cycle base | (the handout) | none | `tests/reference/lab1_skeleton/` |
| the 5-stage pipeline | Lab Sheet 2 | `lab1` | `tests/reference/lab2_pipeline/` |
| hazards and forwarding | Lab Sheet 3 | `lab2` | `tests/reference/lab3_hazards/` |
| branch prediction | Lab Sheet 4 | `lab3` | `tests/reference/lab4_branch/` |
| the M extension | none of sheets 2 to 5 | `lab4` | none (M is in the evaluator's sample) |
| floating point and Zicsr | Lab Sheet 5 | `lab5` | `tests/reference/lab5_fp/` |

The course's sample-test README (`tests/reference/README.md`) states the
offset: its folders "are named for the *lab sheet* number, and the pipeline
lab's code folder is `lab1`, the hazards lab's is `lab2`, the branch lab's
is `lab3`, and the floating-point lab's is `lab5`". So for the pipeline,
hazard and branch labs the sheet number is one higher than the code folder
and the `TODO` marker. Lab Sheet 4 itself calls the hazards lab's pipeline
"Lab 2" (in its comparison column) and starts with `cd lab3`.

One more naming clash: `tests/programs/labsheets/` holds the programs of
two sheets, and both use the names t1 to t4. `t1_counted_loop.s`,
`t2_nested_loops.s`, `t3_alternating.s` and `t4_calls.s` are Lab Sheet 4's;
`t1_fp_arith.s`, `t2_conversions.s`, `t3_special_values.s` and
`t4_fp_program.s` are Lab Sheet 5's.

## 2. Every `TODO(labN)` and what fills it

`grep -rn "TODO(lab" .` in the course's skeleton lists the markers. The
repository's history has the skeleton as handed out as one commit
(`chore: import the course's updated base as given`), so `git diff` from
that commit shows exactly which code was written here.

| marker | where, in the skeleton | filled in here by |
|---|---|---|
| `lab1` | `pipeline/pipeline.c`, `stage_wb()` | `stage_wb()`: raise a carried fault with pc at the instruction, or write `wb_val` to `dst`, count `retired`, stop on an exit |
| `lab1` | `stage_mem()` | `stage_mem()`: copy EX/MEM to MEM/WB, do the load (`mem_load()`, `extend_load()`) or store, turn an out-of-bounds access into a fault and return 1 |
| `lab1..lab3, lab5` | `stage_ex()` | `stage_ex()` and `run_handler()`: forwarded operands; address of a load/store; the instruction's own handler on a scratch `CPUState` holding only its operands, pc and fcsr; fcsr written back; exit and faults; branch statistics and `update()`; jal/jalr counts; the redirect |
| `lab1` | `stage_id()` | `stage_id()`: squash (counting wrong-path ones) or stall, else decode, `control_from_instr()`, read up to three sources |
| `lab1` | `stage_if()` | `stage_if()`: stop, redirect (counting the squashed fetch), hold on a stall, else fetch with a fault on an address outside memory, predict, advance |
| `lab1/lab5` | `pipeline/control.c`, `control_from_instr()` | `control_from_instr()`: sources, destination, memory width, branch/jump/ecall, per format, in the x or f file by the `IF_*_FP` flags |
| `lab2` | `pipeline/pipeline.c`, `forward_mux()` | `forward_mux()`: EX/MEM's `alu_result`, MEM/WB's `wb_val`, or the register file, counting `forwards` |
| `lab2` | `pipeline/hazard_stall.c` | `decide_stall()`, `reads()`, `depends_on()` |
| `lab2` | `pipeline/hazard_forward.c` | `decide_forward()`, `forward_source()`, `reads()` |
| `lab3` | `pipeline/pipeline.c`, `predict_next()` | `predict_next()`: a branch asks the predictor about pc + `imm_b`, a `jal` goes to pc + `imm_j`, the rest to pc + 4 |
| `lab3` | `pipeline/bp_static.c` | `predict_btfn()`: `return target < pc;` |
| `lab3` | `pipeline/bp_dynamic.c` | `predict_1bit()`, `update_1bit()`, `predict_2bit()`, `update_2bit()` |
| `lab4` | `isa/rv32m.c`, eight handlers | `exec_mul()` to `exec_remu()`, with `high_word()` |
| `lab5` | `isa/rv32f.c`, suggested helpers and every handler | `rounding_mode()`, `host_rounding()`, `host_flags()`, `host_float_op()`, `host_double_op()`, `round_ties_away()`, `fp_arith()`, `fp_to_int()`, `int_to_fp()`, `mem_fault()`, `arith()`, `min_max()`, `to_int()`, `from_int()` and the 26 `exec_*` handlers |
| `lab5` | `isa/zicsr.c`, six handlers | `csr_field()`, `csr_access()` and `exec_csrrw()` to `exec_csrrci()` |

Outside the markers, `main.c` changed in one place (an option it does not
understand is a warning, `assumptions.md`), and the `Makefile` gained the
`check`, `fuzz` and `submission` targets. Everything else (`core/`,
`assembler/`, `ui/`, `isa/rv32i_base.c`, every header in `pipeline/`, the
registration tables of `rv32m.c`, `rv32f.c` and `zicsr.c`, `hazard_none.c`,
the not-taken predictor, `pipeline_step()`, `pipeline_format_stats()`) is
the course's, unchanged.

## 3. The lab sheets

### Lab Sheet 2: Building a Five-Stage Pipeline (code folder `lab1`)

It asked to turn the single-cycle simulator into a 5-stage pipeline in a
new `pipeline/` folder: control signals derived in decode from the
instruction format (`control_decode()`), one C structure per pipeline
register, five stages advanced once per clock with a snapshot of the
latches taken at the top of the cycle, faults carried down the latches and
raised in WB (so that fetching past the final `ecall` cannot kill the
program), `ecall` executed in WB, a naive stall on any of the three latches
ahead, branches and jumps resolved in EX with a flush, and the identity
`cycles = retired + stalls + flushes + 4`. The single-cycle model stays as
the oracle: the pipeline must leave the same registers.

Its figures (single-cycle / pipeline cycles, stalls, flushes) are 53 / 108,
40, 11 for `sample1_sum_loop.s` and 13 / 26, 8, 1 for
`sample2_mem_and_branches.s`, from that sheet's design: a stall waits until
the producer has left all three latches (3 cycles at distance 1), and a
flush costs one cycle. The final design, which the skeleton's frame fixes,
is different: its stall unit waits 2 cycles at distance 1 (WB writes before
ID reads), a redirect costs 2 cycles, and a `jal` is redirected in IF for
nothing. With `--hazard stall --predictor not-taken`,
`tests/programs/handout/sample1_sum_loop.s` takes 89 cycles with 30
stalls and 1 redirect, and `sample2_mem_and_branches.s` 26 cycles with 7
stalls and 1 redirect (the same 26 as the sheet, made up differently). The
sheet's figures are not reproduced, and are not meant to be. (Its
`sample3_hazards.s` is not in this repository.)

In the final skeleton the pieces have other names: `Control` and
`control_from_instr()` (`pipeline/control.h`, `pipeline/control.c`), the
latches in `pipeline/pipeline.h`, `pipeline_step()`, which evaluates the
stages from WB back to IF on the latches in place after taking a snapshot
for the hazard unit, and `ecall` executed in EX on its latched a7 and a0.

### Lab Sheet 3: Data Hazards (code folder `lab2`)

It asked for a hazard detection unit in ID that stalls (holding IF and ID
and sending a bubble into EX), a forwarding unit feeding EX from EX/MEM and
MEM/WB (the newer producer wins), load-use detection (the one stall
forwarding cannot remove), and counters for stalls and forwards, with both
policies kept selectable for comparison. Here those are the plug-in hazard
units of `pipeline/hazard.h`, selected with `--hazard none|stall|forward`:
`hazard_stall.c`, `hazard_forward.c`, and the course's `hazard_none.c`
(no hazard handling, as a pipeline without the lab would behave).

Its section 9 tables come from the sheet's design (3-cycle stalls at
distance 1, 1-cycle flushes): `micro.s` 15 cycles with 6 stalls / 9 with
forwarding; `sample1_sum_loop.s` 108 / 68; `sample2_mem_and_branches.s`
26 / 18; `sample4_data_hazards.s` 69 cycles with 35 stalls / 36 with 2
stalls. Here (`tests/programs/handout/`, `--predictor not-taken`):

| program | `--hazard stall` | `--hazard forward` |
|---|---|---|
| `micro.s` | 15 cycles, 6 stalls | 9 cycles, 0 stalls, 4 forwards |
| `sample1_sum_loop.s` | 89 cycles, 30 stalls | 59 cycles, 0 stalls, 26 forwards |
| `sample2_mem_and_branches.s` | 26 cycles, 7 stalls | 19 cycles, 0 stalls, 5 forwards |
| `sample4_data_hazards.s` | 62 cycles, 27 stalls | 37 cycles, 2 stalls, 19 forwards |

The sheet's Appendix A, though, gives figures for `sample4_data_hazards.s`
that belong to the final design ("stall 62 cycles with 27 stalls; forward
37 cycles with 2 stalls and 19 forwards"), and those are reproduced exactly.
`micro.s` matches the table's cycles for a different reason: the sheet
stalls 3 cycles for each of its two distance-1 dependences, the final
design 2 cycles for each of three (the `ecall` waits for the `addi a7`
right before it), as the program's header explains.

The course's lab 3 sample tests (`tests/reference/lab3_hazards/`) are yet
another thing: their goldens were made by the reference simulator of that
lab, which differs from the final design only in having no branch
prediction and resolving `jal` in EX. `tests/check_reference.py` rebuilds
that difference and matches all of them (`evaluation.md`).

### Lab Sheet 4: Branch Prediction (code folder `lab3`)

The `BranchPredictor` interface (`predict()` consulted in IF, `update()`
called in EX, a 64-entry table indexed by pc bits 7..2) and all the
pipeline wiring were given. It asked for the two static predictors
(not-taken, backward-taken/forward-not-taken), the 1-bit predictor (last
outcome per entry, starting not taken) and the 2-bit saturating counter
(starting weakly not taken, predicting taken at 2 or 3, saturating at 0
and 3), and for an account of every cycle lost to control, with
`cycles = retired + 4 + 2 x redirects + stalls` and `redirects =
mispredicts + jalr`: `jal` is redirected in IF for nothing and `jalr` is
never predicted. (Here, strictly, `redirects <= mispredicts + jalr`: a
`jalr` whose target is the next instruction is not a redirect.)

This is the final design, and the sheet's figures are reproduced. The four
programs in `tests/programs/labsheets/` rebuilt from the sheet pin them
with `@expect-counters` for the forward unit (the sheet's default):

| program | branches | not-taken | btfn | 1bit | 2bit | single-cycle |
|---|---|---|---|---|---|---|
| `t1_counted_loop.s` | 10 | 59 (9) | 43 (1) | 45 (2) | 45 (2) | 37 |
| `t2_nested_loops.s` | 16 | 78 (11) | 66 (5) | 76 (10) | 70 (7) | 52 |
| `t3_alternating.s` | 16 | 76 (11) | 64 (5) | 74 (10) | 74 (10) | 50 |
| `t4_calls.s` | 20 | 278 (2) | 278 (2) | 280 (3) | 278 (2) | 219 |

(cycles, with mispredicts in brackets; `t3_alternating.s` also pins
`jal=4`, and `t4_calls.s` `jal=33 jalr=18 stalls=15`). The sheet's trace
of `t1_counted_loop.s` with `--predictor 2bit` (its section 4, cycles 7, 8
and 11 to 13, the mispredict and then the loop running without a bubble)
comes out line for line:

```
[cycle     7] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008
[cycle     8] IF 0x00000008 | ID ---------- | EX ---------- | MEM 0x00000010 | WB 0x0000000c
[cycle    11] IF 0x00000008 | ID 0x00000010 | EX 0x0000000c | MEM 0x00000008 | WB ----------
[cycle    12] IF 0x0000000c | ID 0x00000008 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008
[cycle    13] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000010 | WB 0x0000000c
```

and so does its statistics block for that run (retired 37, CPI 1.216,
stalls 0, branches 10, mispredicts 2, accuracy 80.0%, redirects 2,
squashed 4), except `forwards`: the sheet shows 12, the rebuilt program
gives 23 (`forwards` is not graded). Not checked: the sheet's comparison
column for the previous lab's pipeline (59, 78, 84, 344 cycles), which
belongs to the earlier design.

### The M extension (`TODO(lab4)`)

None of the four sheets covers it. Lab Sheet 5 mentions that its folder
"also contains the M extension (mul, div, rem and family) as given code";
in the final skeleton the eight handlers are `TODO(lab4)`, with their
semantics and the C pitfalls in the comment at the top of `isa/rv32m.c`.
`05-m-and-f-extensions.md`, section 1.

### Lab Sheet 5: Floating-Point Arithmetic, RV32F (code folder `lab5`)

It asked for the 26 F instructions in `isa/rv32f.c`, in four tasks: the
instructions that only move bits (loads, stores, sign injection, moves,
`fclass.s`), the arithmetic with correct rounding in all five modes, the
rules where RISC-V differs from C (comparisons, min/max, conversions), and
the accrued flags, read back with the CSR instructions. Its central claim
is that the pipeline needs no change: operand flags beside the registry,
unified register numbers and the third source `src3` were provided in
advance, and fcsr, read and written in EX in program order, needs no hazard
logic. `05-m-and-f-extensions.md` covers all of it.

The sheet's lab folder gave more than the final skeleton does: an
`isa/fp_helpers.c` with `resolve_rm`, `host_mode`, `fflags_of`, `d2f` and
`fp_arith`, and a complete `isa/zicsr.c`. In the final skeleton both are
left to write, so here they are `rounding_mode()`, `host_rounding()`,
`host_flags()`, `round_ties_away()` with `host_double_op()`, and
`fp_arith()`, all in `isa/rv32f.c`, and the handlers of `isa/zicsr.c`.

The sheet's figures (its section 9), against the four programs of
`tests/programs/labsheets/` rebuilt from its descriptions (the sheet's own
programs were not handed out):

| program | sheet, forward unit: cycles / stalls / forwards | here | sheet, stall unit: cycles / stalls | here |
|---|---|---|---|---|
| `t1_fp_arith.s` | 41 / 1 / 11 | 41 / 1 / 12 | 56 / 16 | 52 / 12 |
| `t2_conversions.s` | 113 / 0 / 47 | 113 / 0 / 48 | 167 / 54 | 144 / 31 |
| `t3_special_values.s` | 76 / 0 / 7 | 76 / 0 / 8 | 85 / 9 | 83 / 7 |
| `t4_fp_program.s` | 159 / 14 / 61 | 159 / 14 / 65 | 261 / 116 | 228 / 83 |

The single-cycle counts (36, 109, 72, 133) and the forward unit's cycles
and stalls are reproduced and pinned by the programs; so are the sheet's
checkpoints (`fcsr = 0x00000001` for `t1_fp_arith.s`, `12000014141000`
printed by `t4_fp_program.s`). The forwards counts and the stall-unit
figures are not, and the programs' headers say so.

One observation about the forwards. In the final design an `ecall` reads
a7 and a0 in ID like any other source, so they can be forwarded to it.
With two `nop`s inserted before every `ecall` of a copy of each program
(so that each `ecall` finds a7 and a0 in the register file), `./rvsim`
gives 11, 47, 7 and 61 forwards: the sheet's figures. The differences in
the table are exactly the operands forwarded to `ecall`s, which suggests
that the sheet's figures come from a pipeline that did not forward to
`ecall` (Lab Sheet 2 has `ecall` executed in WB). The course's final
reference does forward to it: the evaluator's `sample.txt` has
`forwards = 50`, which this simulator reproduces, and the same two-`nop`
copy of `sample.s` gives 47.

The stall-unit figures point the same way. A scratch copy of the
simulator whose stall unit also waits for a producer in WB (three cycles
at distance 1, as Lab Sheets 2 and 3 describe, instead of two), run on
copies of the four programs with three `nop`s before every `ecall` (so
that no `ecall` waits for a7 or a0), gives exactly the sheet's stall
counts: 16, 54, 9 and 116. So the rebuilt programs are faithful to the
sheet's, and its forwards and stall-unit figures belong to an earlier
design. The final reference waits only for EX and MEM: a stall unit that
also waits for WB misses the course's lab 5 sample tests (`f1_broad` gives
69 cycles instead of the golden's 61).

The course's lab 5 sample tests (`tests/reference/lab5_fp/`) were made by
the final reference simulator, with the stall unit as well as the forward
unit, and they are reproduced byte for byte (`evaluation.md`).

## 4. What the earlier version of this project did differently

The first version was built lab by lab on an extended base of its own
(the git tag `own-base-v1`). Among other extras it had a `--lab N` option,
to behave as each lab's own reference simulator, and the `--pipeline` and
`--pipeline-forward` options that Lab Sheets 2 and 3 use in their
commands. The current version has none of these: it follows only the
final design, which is the one the course's evaluator grades.
`assumptions.md`, section 6, lists how the two versions differ and why
the move was made.
