# Study notes

What the simulator does, how the code does it, and what to show and say in
the demo and viva. Read them in this order:

- [assignment.md](assignment.md): what was asked, every assumption made (and
  why), and where each lab topic lives in the code
- [labs.md](labs.md): where the labs are, simulator lab sheets 2 (the
  pipeline), 3 (forwarding), 4 (branch prediction) and 5 (floating point)
  task by task against this code, and their reference figures
- [../../RUNNING.md](../../RUNNING.md): how the course evaluates the
  submission (`make submission`), how to build, run the demo and run the
  tests
- [01-simulator-basics.md](01-simulator-basics.md): the handout's
  registry-driven design, what was generalised (compute functions, register
  classes, mask/match decoding), the memory map, one instruction end to end,
  the assembler, syscalls, RV32M
- [02-pipeline.md](02-pipeline.md): the five stages, the latches, why the
  stages are simulated back to front, the functional units (1 cycle, or
  multi-cycle with `--latency hp`), `ecall` serialization and CSR
  instructions in EX, precise faults, `--trace` (the reference `ui/`'s
  line) and `--diagram`
- [03-hazards-forwarding.md](03-hazards-forwarding.md): RAW, load-use,
  structural and WAW (multi-cycle units only) and control hazards; the
  `none` (lab 2), `stall` and `forward` units with the textbook conditions;
  measured CPI with and without forwarding
- [04-branch-prediction.md](04-branch-prediction.md): lab sheet 4's four
  predictors and three more, the 2-cycle misprediction penalty, gshare,
  measured accuracy, why `jalr` always misses
- [05-floating-point.md](05-floating-point.md): IEEE 754 single, the RV32F
  instructions, rounding modes (and how RMM is done), NaNs, flags, lab sheet
  5's pipeline (`fcsr` in EX, why it needs no hazard logic, the rollback on
  a fault), where RARS differs from the spec, the FP units in the pipeline
- [testing.md](testing.md): the annotated test programs, the 22-configuration
  runner, the course's sample tests against the reference implementation's
  outputs, the course's evaluator on everything it can grade, the RARS
  checker and the fuzzer
- [demo.md](demo.md): a step-by-step demo covering every lab topic
- [modifications.md](modifications.md): where to make the changes most likely
  to be asked for

Each topic file opens with an "In short", then follows the same order: the
idea, the code (files and functions), real output, the demo, likely viva
questions with answers, and likely code changes with where to make them.

Every command in the notes runs the finished simulator (`--hazard forward
--predictor 2bit` unless the options say otherwise, each option
independent), as the course's evaluator runs it; `--lab 2` (no hazard
handling) and `--lab 3` (no prediction) reproduce those labs' reference
simulators, see [../../README.md](../../README.md#which-lab-a-command-runs).
The batch dump is the reference `ui/`'s (no f registers): `--fregs`,
`--stats`, `--diagram` and `--dump-mem` add to it.

The example programs used in the notes are in `docs/examples/`; they carry
`@expect` annotations, so `make check` runs them too. Every output quoted was
produced by running the simulator. The handout's own manual and
slides are in `docs/handout/`.
