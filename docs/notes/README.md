# Study notes

What the simulator does, how the code does it, and what to show and say in
the demo and viva. Read them in this order:

- [assignment.md](assignment.md): what was asked, every assumption made (and
  why), and where each lab topic lives in the code
- [labs.md](labs.md): where the labs are, simulator lab sheets 2 (the
  pipeline), 3 (forwarding) and 4 (branch prediction) task by task against
  this code, and their reference figures
- [01-simulator-basics.md](01-simulator-basics.md): the handout's
  registry-driven design, what was generalised (compute functions, register
  classes, mask/match decoding), the memory map, one instruction end to end,
  the assembler, syscalls, RV32M
- [02-pipeline.md](02-pipeline.md): the five stages, the latches, why the
  stages are simulated back to front, multi-cycle functional units,
  serializing instructions, precise faults, `--trace` and `--diagram`
- [03-hazards-forwarding.md](03-hazards-forwarding.md): RAW, load-use,
  structural, WAW and control hazards; the `stall` and `forward` units with
  the textbook conditions; measured CPI with and without forwarding
- [04-branch-prediction.md](04-branch-prediction.md): lab sheet 4's four
  predictors and three more, the 2-cycle misprediction penalty, gshare,
  measured accuracy, why `jalr` always misses
- [05-floating-point.md](05-floating-point.md): IEEE 754 single, the RV32F
  instructions, rounding modes (and how RMM is done), NaNs, flags, where RARS
  differs from the spec, the FP units in the pipeline
- [testing.md](testing.md): the annotated test programs, the 19-configuration
  runner, the RARS checker and the fuzzer
- [demo.md](demo.md): a step-by-step demo covering every lab topic
- [modifications.md](modifications.md): where to make the changes most likely
  to be asked for

Each topic file opens with an "In short", then follows the same order: the
idea, the code (files and functions), real output, the demo, likely viva
questions with answers, and likely code changes with where to make them.

The example programs used in the notes are in `docs/examples/`; they carry
`@expect` annotations, so `make check` runs them too. Every output quoted was
produced by running the simulator. The handout's own manual and
slides are in `docs/handout/`.
