# Handouts

The course's own documentation of the code this simulator is built on.
None of it is part of the submission zip.

* `lab5_skeleton_README.md`: the README of the updated base
  (`riscv_sim_base_updated`, the Lab 5 skeleton) that the simulator is now
  built on. It lists which files are complete and which had their logic
  left as `TODO`s.
* `RISC-V_Simulator_Codebase_Manual.md`: a file-by-file walk through the
  original `riscv_sim_base` project (CPU state, memory, the instruction
  registry, the decoder, the single-cycle execute cycle, the RV32I
  handlers and the two-pass assembler). The updated base kept all of that
  and added the f registers, `fcsr`, the F and CSR instruction formats and
  the pipeline; `docs/notes/01-simulator-basics.md` describes the code as
  it is now.
* `RV32I_Processor_Simulator.pdf`: the slide deck that goes with the
  manual.
