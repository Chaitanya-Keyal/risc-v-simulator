# CS F342 Computer Architecture: RISC-V simulator

An RV32IMF simulator in C. It assembles a RISC-V assembly program and runs
it either one instruction per cycle or on a 5-stage pipeline (IF, ID, EX,
MEM, WB) with a selectable hazard unit and branch predictor, then prints
the final registers and the pipeline's statistics.

It is built on the course's updated base (`riscv_sim_base_updated`, the
Lab 5 skeleton): the course provides the CPU state, memory, assembler,
decoder, user interface and the frame of the pipeline, and leaves the logic
as `TODO`s. This repository fills in all of them.

**To submit, build, run or test: [RUNNING.md](RUNNING.md).**
Explanations of how everything works: [docs/notes/](docs/notes/README.md).

## Quick start

```bash
make                                   # builds ./rvsim, no warnings
./rvsim tests/evaluator/sample.s --batch          # forward unit + 2-bit predictor (the defaults)
./rvsim prog.s --batch --hazard stall --predictor btfn
./rvsim prog.s --batch --single-cycle
make check                             # the four test scripts (tests/README.md)
```

`tests/evaluator/` (the course's evaluator package) and `docs/handout/`
(its handouts) are kept in the repository but left out of the submission
zip.

## What is ours

The course's base as handed out is one commit of this repository
(`chore: import the course's updated base as given`), so `git diff` from
it shows exactly which code was written here:

| File | What we wrote |
|---|---|
| `pipeline/pipeline.c` | the five stages (`stage_if`, `stage_id`, `stage_ex`, `stage_mem`, `stage_wb`), the forwarding mux, the IF pre-decoder's `predict_next()`, and `run_handler()`, which runs an instruction's single-cycle handler on its latched operands |
| `pipeline/control.c` | `control_from_instr()`: which registers an instruction reads and writes, whether it touches memory, whether it can redirect the PC |
| `pipeline/hazard_stall.c` | the stall unit: wait in ID until every producer has written back |
| `pipeline/hazard_forward.c` | the forward unit: EX/MEM and MEM/WB forwarding, load-use stall |
| `pipeline/bp_static.c`, `pipeline/bp_dynamic.c` | the btfn, 1-bit and 2-bit predictors |
| `isa/rv32m.c` | the 8 M-extension instructions |
| `isa/rv32f.c` | the 26 F-extension instructions: rounding modes, exception flags, NaN rules, conversions |
| `isa/zicsr.c` | the 6 CSR instructions on `fflags`, `frm`, `fcsr` |
| `main.c` | one change: an option that is not understood is a warning, not an error |
| `tests/`, `docs/`, the `check`, `fuzz` and `submission` targets of the `Makefile` | all of it, except `tests/evaluator/`, `tests/reference/` and `docs/handout/` (the course's; `docs/handout/README.md` is ours) |

Everything else (`core/`, `assembler/`, `ui/`, `isa/rv32i_base.c`, the
headers in `pipeline/`, the rest of `main.c` and of the `Makefile`) is the
course's code, byte for byte.

## How the pipeline behaves

* **Stages.** IF fetches and predicts the next PC. ID decodes and reads the
  register file. EX computes (and resolves branches and jumps). MEM does
  the load or store. WB writes the register and retires the instruction.
  WB writes before ID reads in the same cycle.
* **Hazard unit** (`--hazard`). `forward` (default) takes a newer value
  from the EX/MEM or MEM/WB latch and stalls one cycle only when a loaded
  value is used by the next instruction. `stall` holds an instruction in ID
  until its producers have left MEM: 2 cycles if the producer is right
  ahead, 1 if it is two ahead. `none` does neither and computes with stale
  values, on purpose.
* **Branch predictor** (`--predictor`). `not-taken`; `btfn` (backward
  taken, forward not taken); `1bit` (last outcome); `2bit` (saturating
  counter, default). The dynamic ones keep their state in one table of 64
  entries indexed by `pc[7:2]`. The prediction is made in IF. A wrong one
  is found in EX and costs 2 cycles. `jal` costs nothing (IF reads its
  target from the instruction); `jalr` costs 2 cycles, since IF cannot
  know its target, unless that target happens to be the next instruction.
* **Counting.** `cycles = retired + 4 + stalls + 2 x redirects` for a
  program that runs to its exit, and `squashed = 2 x redirects`.
* **Faults** (illegal instruction, access outside the 1 MB of memory) are
  carried down the pipeline and raised in WB, so one on a wrong path never
  fires, and the registers are exactly those of the instructions before it.
* **Floating point.** The f registers hold raw bit patterns and go through
  the same hazard unit as the x registers. `fcsr` (rounding mode and
  exception flags) is read and written in EX, in program order.

## How it is evaluated

The course grades a submission with its `evaluate.py`
(`tests/evaluator/`): it copies the submission, replaces `ui/` with its
reference `ui/`, runs `make`, runs `./rvsim test.s --batch <options of the
test's "# RUN:" line>` and compares the final registers and the counters
with the reference simulator's output. `make check` does the same with the
course's own script on the sample test and on every run of the course's
lab 4 and lab 5 sample tests, and `make submission` does it on the zip
itself. See [RUNNING.md](RUNNING.md).

## Layout

```
main.c               command line; builds the machine and hands it to ui/
core/                CPU state (x and f registers, fcsr), memory, instruction registry,
                     decoder, single-cycle executor, the SimEngine interface
assembler/           two-pass assembler: text -> memory image
isa/                 the instructions: rv32i_base.c, rv32m.c, rv32f.c, zicsr.c
pipeline/            pipeline.c (latches, stages, statistics), control.c,
                     hazard*.c (the hazard units), bp_*.c and branch_predictor.c (the predictors)
ui/                  the course's reference ui/: register dump, --trace, the debugger
tests/               test programs and the scripts that check them (tests/README.md);
                     tests/evaluator/ is the course's evaluator package (not in the zip)
docs/notes/          how it all works, written to study from
docs/handout/        the course's original documentation of the base (not in the zip)
```
