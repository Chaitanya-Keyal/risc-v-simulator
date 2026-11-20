# Tests

`make check` runs the first four scripts below. Each prints one summary
line and exits with an error if anything fails.

| Script | What it checks |
|---|---|
| `run_tests.py` | every program in `programs/` under the single-cycle model and all 12 hazard unit x predictor combinations of the pipeline |
| `check_fp.py` | every floating-point instruction, under every rounding mode, against exact arithmetic |
| `check_reference.py` | the course's sample tests in `reference/` against the reference simulator's output, in full (the lab 2 and lab 3 pipeline ones on a copy built with `jal` resolved in EX and run with `--predictor not-taken`: those labs' two design differences) |
| `check_evaluator.py` | the course's evaluator in `evaluator/`: its build, its grading of the sample and of the lab 4 and lab 5 sample tests |
| `fuzz.py` | random programs: every model must agree (`make fuzz`) |
| `check_rars.py` | the programs' expected values against RARS 1.6 (optional: needs Java and the RARS jar) |

`simlib.py` (running `./rvsim`, reading its dump) and `annotations.py` (the
expectations written in a program's comments) are shared by the scripts.

## The folders

* `programs/`: our test programs, grouped by subject (`programs/README.md`).
* `reference/`: the course's sample tests, as handed out: 15 programs,
  three per lab, with the reference simulator's output for every `# RUN:`
  line (labs 2 to 5; the lab 1 programs have none, and the course's table
  of cycle counts covers them).
* `evaluator/`: the course's self-check package, as handed out:
  `evaluate.py`, the reference `ui/` it builds with, and a sample test with
  its expected output. It is not part of the submission zip.

## How a program states what it must compute

In comments, anywhere in the file:

```asm
# @expect a0=55 t1=0x37 s2=-1          integer registers at the end
# @expect-freg fa0=1.5 ft1=0x7fc00000  FP registers: raw bits in hex, or a float literal
# @expect-fflags 0x11                  the exception flags (fcsr bits 4..0)
# @expect-status MEM_FAULT             the final status (default ECALL_EXIT)
# @expect-output "55"                  what the program prints
# @expect-counters forward/* cycles=13 stalls=1
# @args --max-cycles 200               extra simulator options for every run
# @rars no                             RARS cannot run this program
```

Registers, flags, status and output are checked in every model that
handles hazards (single-cycle, and the pipeline with the stall and with
the forward unit, under every predictor), and those models must also agree
with each other on everything else: all registers, `fcsr`, `pc`. Without a
hazard unit (`--hazard none`) results are wrong by design, so only the
counters are checked.

`@expect-counters` pins counters of the configurations whose name matches
the pattern: `forward/2bit`, `stall/*`, `*/btfn`, `*/*` (every pipeline
run), `single-cycle`. The counters are `cycles`, `retired`, `stalls`,
`forwards`, `branches`, `mispredicts`, `jal`, `jalr`, `redirects`,
`squashed`.

Expected values are worked out from the program by hand, checked with
RARS, or taken from the course's lab sheets; they are never copied from
what the simulator prints. The comments of the programs in
`programs/timing/` show the derivation of every counter.

Independently of any annotation, every pipeline run must satisfy

```
squashed = 2 x redirects
mispredicts <= redirects <= mispredicts + jalr
mispredicts <= branches
cycles = retired + 4 + stalls + 2 x redirects      (a program that runs to its exit)
cycles = retired + 5 + stalls + 2 x redirects      (one that ends in a fault: the
                                                    faulting instruction's cycle in WB)
```

and, with a hazard unit, retire exactly as many instructions as the
single-cycle model executes.
