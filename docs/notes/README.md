# Study notes

These notes explain the RV32IMF simulator in this repository well enough to
present it and answer questions about it: the machine the course's base
provides, the pipeline, the hazard units and branch predictors, the M and
F extensions, how the course grades the result, how it is tested, the
assumptions behind it and how it grew out of the labs. This page lists
the notes, suggests an order to read them in, and ends with the whole
simulator on one screen; every figure on it comes from runs of `./rvsim`
and the test scripts on the current code.

## The notes

| note | what it covers |
|---|---|
| [01-simulator-basics.md](01-simulator-basics.md) | the machine and the course's given code: the assembler, the ISA registry, the decoder, the CPU state, memory, the single-cycle model |
| [02-pipeline.md](02-pipeline.md) | the 5-stage pipeline: stages, latches, one clock cycle in `pipeline_step()`, faults |
| [03-hazards-forwarding.md](03-hazards-forwarding.md) | data hazards and the three hazard units (`none`, `stall`, `forward`) |
| [04-branch-prediction.md](04-branch-prediction.md) | control hazards and the four branch predictors |
| [05-m-and-f-extensions.md](05-m-and-f-extensions.md) | the M extension, the F extension (rounding, flags, NaNs, conversions), Zicsr, floating point in the pipeline |
| [evaluation.md](evaluation.md) | how the course's `evaluate.py` grades a submission, the marks, `make submission`, and the evidence that the simulator matches the reference |
| [testing.md](testing.md) | the test scripts, the annotation format, the counter identities, the test programs, adding a test, debugging a failure |
| [assumptions.md](assumptions.md) | decisions, behaviour the course leaves open, host dependence, what is inherited from the base, differences from RARS, the earlier version |
| [labs.md](labs.md) | which lab added what, the three lab numberings, every `TODO(labN)` and the code that fills it, which lab-sheet figures are reproduced |
| [demo.md](demo.md) | a demonstration script |

## Reading order

1. **01 to 05, in order.** Each builds on the one before: the given
   machine, the pipeline built from its handlers, the hazards the pipeline
   creates, the control hazards, then the extensions and how floating point
   goes through the pipeline.
2. **evaluation.md**, then **testing.md**: how the work is judged, and
   why it can be trusted.
3. **assumptions.md**: the corners, which are where questions tend to go.
4. **labs.md**: the history, and the map from each lab to the code; useful
   for questions phrased in terms of a lab sheet.
5. **demo.md** last, to rehearse.

[`RUNNING.md`](../../RUNNING.md), at the top of the repository, is the
practical companion: building, running, submitting, testing.

## The simulator on one screen

**What it is.** A simulator for RV32I with the M and F extensions and the
Zicsr instructions on `fflags`, `frm` and `fcsr`. It assembles one `.s`
file and runs it either one instruction per cycle (`--single-cycle`) or on
a 5-stage pipeline, then prints the registers, fcsr, pc, the status and,
for the pipeline, its counters.

**The machine** (the course's base). One flat block of 1 MB from address
0, holding code and data in source order; execution starts at `main`.
Every register starts at 0, `sp` included. `ecall` with a7 = 1 prints a0,
with a7 = 10 exits; anything else is ignored with a warning. Every
instruction is a handler in the ISA registry; the pipeline runs the same
handlers as the single-cycle model.

**The pipeline.**

* IF fetches and predicts the next address: a branch asks the predictor,
  a `jal` goes to its target, everything else (`jalr` too) to pc + 4.
* ID decodes and reads up to three source registers; WB writes before ID
  reads in the same cycle.
* EX runs the instruction's handler on its operands (or computes a load's
  or store's address), resolves branches and jumps, and reads and writes
  fcsr, in program order.
* MEM loads or stores. WB writes the result and retires the instruction.
* A fault (illegal instruction, access outside memory) is carried to WB
  and raised there, so the state is precise and a wrong-path fault never
  fires. A program that exits or faults ends in the same state as in the
  single-cycle model under every hazard unit except `none`; the tests
  check that on every program.

**Hazard units** (`--hazard`, default `forward`). `forward`: operands from
EX/MEM or MEM/WB, and one stall when an instruction uses the value loaded
by the instruction right before it. `stall`: no forwarding; an instruction
waits in ID until its producers have left MEM (2 cycles behind its
producer at distance 1, 1 cycle at distance 2). `none`: neither, so values
can be stale, on purpose. Registers are numbered in one space (x1..x31 are
1..31, f0..f31 are 32..63), so f registers take the same paths.

**Branch predictors** (`--predictor`, default `2bit`). `not-taken`; `btfn`
(backward taken, forward not taken); `1bit` (last outcome); `2bit`
(saturating counter, starting weakly not taken). The tables have 64
entries indexed by pc bits 7..2. A mispredicted branch, and every `jalr`
whose target is not pc + 4, costs 2 cycles (the two younger instructions
are squashed); a `jal` costs nothing.

**Floating point.** f registers hold raw bit patterns. Arithmetic runs on
the host FPU in the requested rounding mode (static in the instruction, or
dynamic from frm), with RISC-V's rules applied by hand: the canonical NaN
0x7fc00000, ties away from zero (rmm), min/max, quiet and signalling
comparisons, saturating conversions, NV for inf x 0 + qNaN. A reserved
rounding mode, or an unknown CSR, is an illegal instruction.

**Counters** (the pipeline's statistics block).

| counter | counts |
|---|---|
| `cycles` | clock cycles (on the status line) |
| `retired` | instructions that completed WB |
| `stalls` | cycles in which ID was held by the hazard unit |
| `forwards` | operands taken from EX/MEM or MEM/WB (not graded) |
| `branches`, `mispredicts` | conditional branches executed, and those whose prediction was wrong |
| `jal`, `jalr` | jumps executed |
| `redirects` | times EX corrected the fetch address: mispredicts plus `jalr`s not to pc + 4 |
| `squashed` | wrong-path instructions discarded, 2 per redirect |

For a program that exits: `cycles = retired + 4 + stalls + 2 x redirects`.
`CPI` and `accuracy` are derived; the course grades `cycles`, `retired`,
`stalls`, `branches`, `mispredicts`, `jal`, `jalr`, `redirects` and
`squashed` (with `--single-cycle`, `cycles` only).

**Commands.**

```bash
make                                  # build ./rvsim
./rvsim prog.s --batch                # forward unit, 2-bit predictor
./rvsim prog.s --batch --hazard stall --predictor btfn
./rvsim prog.s --batch --single-cycle
./rvsim prog.s --batch --trace        # each stage, every cycle
./rvsim prog.s                        # the debugger ("help")
make check                            # the four test scripts
make fuzz                             # 500 random programs
make submission ID1=<ID1> ID2=<ID2>   # the zip, graded by evaluate.py
```

Other options: `--max-cycles N` (default 1,000,000) and `--mem-size N`
(default 1 MB).
