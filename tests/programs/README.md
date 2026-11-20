# Test programs

Each program states what it must compute in its own comments (the format
is in `../README.md`), and its header explains what it tests and why the
expected values are what they are. `python3 tests/run_tests.py` runs all of
them under the single-cycle model and the 12 hazard unit x predictor
combinations of the pipeline.

| Group | What it covers |
|---|---|
| `basic/` | the RV32I ALU instructions, `lui`/`auipc`, writes to `x0`, the two system calls (print an integer, exit) |
| `memory/` | loads of every width and their sign or zero extension, stores, misaligned accesses, the data directives, arrays, a stack frame |
| `control/` | every branch (signed, unsigned, against zero, operands swapped), jumps, calls and returns, recursion, loop shapes, and three branch-predictor workloads (correlated branches, periodic patterns, nested loops) |
| `rv32m/` | multiplies (all four high/low variants) and divides, including division by zero and `INT_MIN / -1`, which never trap |
| `fp/` | every F instruction: arithmetic, fused multiply-add, min/max, sign injection, comparisons, classification, conversions in both directions, static and dynamic rounding, the exception flags, special values, subnormals, tininess after rounding |
| `csr/` | the Zicsr instructions on `fflags`, `frm` and `fcsr`, and their aliases |
| `hazards/` | dependency chains (integer, FP, mixed), load-use, the order of writes to one register, `--max-cycles` |
| `timing/` | one hazard or control situation per program, with every counter of every configuration worked out by hand in the comments: the place to see why the pipeline takes the cycles it takes |
| `faults/` | illegal instructions, accesses and fetches outside memory, invalid rounding modes, unknown CSRs: the status, and a precise state (everything before the faulting instruction done, nothing after it) |
| `algorithms/` | complete programs: sorts, searches, a sieve, GCD, Collatz, string routines, integer and FP matrix multiply, a dot product, Newton's square root |
| `assembler/` | what the course's assembler does with labels, `.align`, data placed before code, `li` with a label, and every pseudo-instruction and alias it has |
| `handout/` | the sample programs handed out with the course's labs |
| `labsheets/` | the programs of lab sheets 4 and 5, rebuilt from the sheets; the lab sheet 4 ones check the sheet's cycle and misprediction figures for every predictor |

Expected values come from the program itself, worked out by hand, from the
course's lab sheets, or checked in RARS 1.6 (`python3 tests/check_rars.py`
runs every program that RARS can run the same way; the others say why not
with `# @rars no`). They are never copied from the simulator's output.
