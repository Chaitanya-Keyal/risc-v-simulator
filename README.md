# CS F342 Computer Architecture - RISC-V Simulator

A RISC-V simulator in C, built on the course's `riscv_sim_base` handout. It
assembles RV32IMF assembly and runs it either one instruction per cycle or on
a 5-stage pipeline with hazard detection, forwarding, branch prediction and
floating point (1-cycle units as in lab sheet 5, or multi-cycle ones with
`--latency hp`). Both models end every program in the same architectural
state; only the timing differs (the pipeline without hazard handling,
`--hazard none` as in lab 2, is the exception, as in the course's reference
implementation).
`./rvsim prog.s --batch` runs the finished simulator: the pipeline with
forwarding (`--hazard forward`) and the 2-bit predictor (`--predictor
2bit`), lab sheet 5's 1-cycle EX units and `fcsr` in EX. Every option is
independent (`--hazard stall` alone is stall + 2bit), `--batch
--single-cycle` is the handout's single-cycle engine (the reference),
`--pipeline` the stalling pipeline of lab sheet 2 and `--pipeline-forward`
the forwarding pipeline of lab sheet 3. `--lab N` reproduces lab N's
reference simulator for the course's per-lab sample tests
(`tests/reference/`), whose every run prints exactly the reference
implementation's output; lab sheets 2-4's figures still hold
(`docs/notes/labs.md`).

**To build, run the demo or run the tests, see [RUNNING.md](RUNNING.md).**

The handout exactly as it was given is the first commit of this repository
(`chore: import the base simulator handout as given`), so `git diff` against
it shows every change. Longer explanations are in `docs/notes/` (start with
`docs/notes/README.md`).

## How the course evaluates it

The course grades the submission automatically with its `evaluate.py` (the
student package is in `tests/evaluator/`): `python3 evaluate.py
FA_<ID1>_<ID2>.zip test.s expected.txt` copies the submission, replaces
`ui/` with its reference `ui/`, runs `make`, then `./rvsim test.s --batch
<options from the program's # RUN: line>` (stdin closed, 10 s limit), and
scores x1-x31 + pc ("register state match") and the counters `cycles`,
`retired`, `stalls`, `branches`, `mispredicts`, `jal`, `jalr`, `redirects`,
`squashed` ("counter match"; `forwards`, CPI and accuracy are not graded,
and with `--single-cycle` only `cycles`). The hidden tests are 5 programs
with any `--hazard none|stall|forward` / `--predictor
not-taken|btfn|1bit|2bit` combination, or `--single-cycle`; without
options the defaults are `--hazard forward --predictor 2bit`. So `ui/` here
is that reference `ui/` byte for byte, the engine is driven through
`core/sim_engine.h`, and our own extras live in `app/`. `make submission
ID1=<id> ID2=<id>` builds the zip and grades it with `evaluate.py`, and
`make check` grades the sample and every gradable run of the course's
sample tests with `evaluate.py`'s own parser; details in
[RUNNING.md](RUNNING.md).

## Layout

```
main.c, machine.c/.h     command line, ISA registration, picks the execution model; machine_engine()
core/                    the engine
  sim_engine.h             SimEngine: the interface the reference ui/ drives an engine through
  cpu_state.c/.h           integer + FP register files, fcsr, pc, status, counters
  memory.c/.h              main memory at 0 and a stack segment at the top of the address space
  isa_registry.c/.h        the instruction table every other part looks things up in
  decoder.c/.h             raw word -> registry entry + fields + immediate
  exec.c/.h                datapath steps shared by both models (operands, memory, commit, faults)
  executor.c/.h            the single-cycle model (the reference)
  csr.c/.h, disasm.c/.h, float_text.c/.h   CSRs, disassembler, Java-style float printing
isa/                     instruction behaviour
  rv32i_base.c             RV32I (+ fence, ebreak)
  rv32m.c, rv32f.c, zicsr.c   multiply/divide, single-precision FP, CSR instructions
  syscalls.c               ecall services (RARS numbering)
assembler/               two-pass assembler
  assembler.c              driver, labels, directives
  asm_lex.c                comments, operands, expressions, registers, strings
  asm_instr.c              instruction encoding and pseudo-instructions
pipeline/                the 5-stage pipeline
  pipeline_state.c/.h      latches (PipeSlot), the Pipeline struct, printing
  pipeline_stages.c        IF, ID, EX, MEM, WB and the cycle function
  pipeline_diagram.c       the --diagram chart (stage of each instruction in each cycle)
  hazard_*.c               hazard detection: none (hazard_none.c), stall (hazard_naive.c), forward (hazard_forwarding.c)
  branch_predictor_*.c     not-taken, btfn, 1bit, 2bit, static-nt, static-t, gshare
  functional_units.c/.h    EX units and their latencies
ui/cli_display.c/.h      the course's reference ui/, byte for byte: batch run and dump, trace line, stats block
app/console.c/.h         our extras: the step debugger, and --stats details, --fregs, --diagram, --dump-mem
tests/                   handout samples, lab sheet programs, 150 annotated programs, debugger scenarios (repl/),
                         the course's sample tests with the reference's outputs (reference/),
                         the course's evaluator package (evaluator/), run_tests.py, check_repl.py,
                         check_cli.py, check_reference.py, check_evaluator.py, check_rars.py, fuzz.py
docs/notes/              study notes: design, pipeline, hazards, prediction, FP, testing, demo, viva
docs/examples/           small programs used in the notes
docs/handout/            the course's codebase manual and slides
```

## Build

Needs `gcc` (any C11 compiler) and `make`. Python 3 is only needed for the
test scripts, and Java + RARS only for `check_rars.py` and the fuzzer's RARS
comparison.

```bash
make                # builds ./rvsim with -Wall -Wextra -O2, no warnings
make test           # runs every tests/*.s in batch mode (smoke test)
make check          # full regression suite: every program x 22 configurations, debugger, CLI, sample tests, evaluator
make fuzz           # 200 random programs, every configuration (and RARS, if installed)
make format         # clang-format the C code (not ui/, the reference's), ruff format the Python
make format-check   # fail if anything is not formatted
make submission ID1=<id> ID2=<id>   # FA_<ID1>_<ID2>.zip from the last commit, graded by evaluate.py
make run PROG=tests/sample1_sum_loop.s        # batch run (from the handout)
make memcheck PROG=tests/sample1_sum_loop.s   # under valgrind, if installed
make clean
```

## Run

```bash
./rvsim tests/t1_counted_loop.s --batch            # the defaults (forward, 2bit), as lab sheet 4: 45 cycles, 2 mispredicts
./rvsim tests/t1_counted_loop.s --batch --predictor btfn   # another predictor: 43 cycles
./rvsim tests/t1_counted_loop.s --batch --hazard stall     # no forwarding (still 2bit): 71 cycles, 26 stalls
./rvsim tests/t1_counted_loop.s --batch --lab 3    # lab 3's pipeline, no prediction: 59 cycles
./rvsim tests/reference/lab2_pipeline/p3_kernel.s --batch --lab 2   # lab 2, no hazard handling: 762 cycles
./rvsim tests/evaluator/sample.s --batch           # the evaluator's sample: prints 121, 68 cycles
./rvsim tests/sample1_sum_loop.s --batch --single-cycle    # the handout's output, byte for byte (53 cycles)
./rvsim tests/sample1_sum_loop.s --pipeline        # lab sheet 2, stalling: 108 cycles, 40 stalls, 11 flushes
./rvsim tests/sample1_sum_loop.s --pipeline-forward   # lab sheet 3, forwarding: 68 cycles, 0 stalls
./rvsim docs/examples/hazards.s --batch --trace    # one line per cycle: the pc in each stage
./rvsim docs/examples/hazards.s --batch --diagram  # instruction x cycle chart
./rvsim docs/examples/hazards.s --batch --fregs    # the f registers and fcsr after the dump
./rvsim tests/sample1_sum_loop.s                   # interactive step debugger (forward, 2bit)
./rvsim tests/sample1_sum_loop.s --single-cycle    # interactive step debugger, single-cycle
echo 5 | ./rvsim prog.s --batch                    # a program that reads input
```

### Which lab a command runs

Without `--lab` every command runs the finished simulator (labs 4 and 5,
what the final evaluation runs): each option is independent, with the
defaults `--hazard forward --predictor 2bit`. The course's reference
implementation was a different program in each lab, though, and its
per-lab sample tests (`tests/reference/`) run the same options with other
meanings (in lab 2 the pipeline has no hazard handling, in lab 3 no
predictor) and each lab prints its own statistics block. `--lab N`
(`apply_lab()` in `main.c`) reproduces them:

| Command line | What runs |
|--------------|-----------|
| `--lab 1` | the single-cycle model |
| `--lab 2` | hazard unit `none` (no stalls, no forwarding, stale reads possible), `static-nt`, 2-cycle redirects, lab 2's statistics block |
| `--lab 3` | hazard unit as given (default `forward`), no prediction (`static-nt`, no BTB, so `jal` also costs 2 cycles), lab 3's block |
| `--lab 4`, `--lab 5` | the defaults |

Options given explicitly (`--hazard`, `--predictor`, `--single-cycle`, ...)
still win over a lab's defaults. A program with hazards gives wrong results
with `--lab 2` or `--hazard none`, as the reference does (sample1 ends in
`ILLEGAL_INSTRUCTION` after 20 cycles); nothing picks that pipeline unless
asked for.

Debugger commands: `step [n]` (cycles), `run`, `regs`, `fregs`, `mem <addr>
<len>`, `break <addr>`, `clearbreak <addr>`, `status`, `stats`, `pipe` (what
each stage held in the last cycle), `help`, `quit`. `run` stops before the
instruction at a breakpoint, with everything before it done: in the pipeline
that instruction waits in ID until every older one has committed, so the
state shown is the single-cycle model's.

| Option | Meaning | Default |
|--------|---------|---------|
| `--batch` | run to completion without interaction, then dump the state | interactive |
| `--max-cycles N` | stop after N clock cycles (batch mode, either model; status `RUNNING`), as in the handout and the reference `run_batch()` | 1000000 |
| `--mem-size N` | main memory size in bytes | 1048576 (1 MB) |
| `--lab N` | behave as lab N's reference simulator (1-5) for its sample tests, [above](#which-lab-a-command-runs) | none: the finished simulator |
| `--model pipeline\|single` | execution model | `pipeline` (`single` with `--lab 1`) |
| `--single-cycle` | same as `--model single` (the reference) | |
| `--pipeline` | lab sheet 2's pipeline in batch mode: `--hazard stall --predictor static-nt --mispredict-penalty 1`, but with the sheet's 3-latch stalling (also waits for a producer in WB) and `ecall` reading `a7`/`a0` at WB, and always with the `--stats` details (sample1: 108 cycles, against 98 with those three options alone) | |
| `--pipeline-forward` | lab sheet 3's: the same with `--hazard forward` (forwarding and load-use detection) | |
| `--hazard none\|stall\|forward` | pipeline hazard unit (`naive`/`forwarding` are old names for the last two) | `forward` (`none` with `--lab 2`) |
| `--predictor NAME` | branch predictor: lab sheet 4's `not-taken`, `btfn`, `1bit`, `2bit`, and `static-nt` (no BTB: `jal` too waits for EX), `static-t`, `gshare`; `--bp` is the same | `2bit` (`static-nt` with `--lab 2`/`--lab 3`) |
| `--mispredict-penalty 2\|1` | cycles a redirect from EX costs: 2 (IF and ID squashed) or 1 (target fetched in the same cycle) | 2 (1 with `--pipeline*`) |
| `--latency U=N,...` | EX latency (1-32 cycles) of a unit: `int`, `fpadd`, `mul`, `div`; `--latency hp` is Hennessy & Patterson's `fpadd=4,mul=7,div=25` | 1 each |
| `--trace` | before each cycle, the reference `ui/`'s line: the pc each stage holds in the coming cycle | off |
| `--stats` | after the dump: where the cycles went (the pipeline always prints its block; `--pipeline*` always add the details) | off |
| `--fregs` | after the dump: the f registers and `fcsr` (the reference `ui/` prints none) | off |
| `--diagram` | after the dump: the pipeline diagram (instruction x cycle) of the first 32 instructions | off |
| `--dump-mem ADDR LEN` | after the dump: a memory range (repeatable) | |

Options may come before or after the program, and `--opt=value` also works.
`--hazard`, `--predictor` and `--mispredict-penalty` given with `--pipeline`
or `--pipeline-forward` override what those imply.

## What is implemented

| Lab topic | What exists | Where |
|-----------|-------------|-------|
| Simulator basics | the handout's registry-driven design, generalised so each instruction is a pure `compute` function plus metadata; the single-cycle model kept as the reference; FP registers, `fcsr`, stack segment | `core/`, `isa/` |
| Pipeline | IF, ID, EX, MEM, WB with IF/ID, ID/EX, EX/MEM, MEM/WB latches, stages run back to front each cycle, precise faults, `ecall` at WB (reading `a7` and `a0` in ID like any source operand, as the reference does; at WB with `--pipeline*`); the lab sheets' counters (`cycles = retired + stalls + flushes + 4`); `--trace` and `--diagram` show it | `pipeline/pipeline_state.*`, `pipeline/pipeline_stages.c`, `pipeline/pipeline_diagram.c` |
| Hazard detection and forwarding | the `none` unit (lab 2: no stalls, no forwarding, stale reads as in the reference), the `stall` unit (waits for producers in EX or MEM; lab sheet 2's 3-latch stalling, which also waits for WB, with `--pipeline*`) and the `forward` unit (EX/MEM and MEM/WB to EX, load-use stall); structural and WAW hazards for multi-cycle units (`--latency`), `ecall` serialization, and an ordering rule that keeps memory faults precise | `pipeline/hazard_*.c` |
| Branch predictor | lab sheet 4's four (`not-taken`, `btfn`, `1bit`, `2bit`; tables of 64 entries indexed by pc[7:2]) and three more behind one interface; `jal` is redirected in IF (labs 4 and 5; labs 2 and 3 have no prediction, `static-nt`), branches and `jalr` resolve in EX and a redirect costs 2 cycles (1 with `--mispredict-penalty 1`) | `pipeline/branch_predictor_*.c` |
| FP operations unit | full RV32F (IEEE rounding modes, canonical NaN, flags) through the registry, as lab sheet 5 asks: FP values forwarded and stalled by the same hazard unit, 1-cycle EX units, `fcsr` read and written in EX in program order (CSR instructions are ordinary instructions; a fault restores `fcsr`); `--latency hp` gives FP add, multiply and divide units with H&P latencies, pipelined except the divider | `isa/rv32f.c`, `isa/zicsr.c`, `core/exec.c`, `pipeline/functional_units.c` |
| Extras | RV32M; Zicsr for `fflags`/`frm`/`fcsr` and the counters; RARS-compatible syscalls; disassembler; `--trace` | `isa/`, `core/` |

## Assembler

The handout's syntax, plus what RARS (the labs' simulator) and the GNU
assembler accept:

* Every registered instruction: RV32I, RV32M, RV32F, `csrrw/s/c[i]`, `fence`
  (with `pred, succ` sets as numbers or `iorw` letters), `fence.i`,
  `fence.tso`, `ecall`, `ebreak`. FP instructions take an optional rounding
  mode (`rne`, `rtz`, `rdn`, `rup`, `rmm`, `dyn`; default `dyn`).
* Pseudo-instructions: `nop li la lla mv not neg seqz snez sltz sgtz sgt sgtu
  sext.b sext.h zext.b zext.h j b jr ret call tail beqz bnez blez bgez bltz
  bgtz bgt ble bgtu bleu fmv.s fabs.s fneg.s fgt.s fge.s csrr csrw csrs csrc
  csrwi csrsi csrci frcsr frsr frrm frflags fscsr fssr fsrm fsflags fsrmi
  fsflagsi rdcycle rdtime rdinstret` (and the `h` counter variants), `unimp`;
  plus the forms `jal label`, `jalr rs`, `jalr rs, imm`, `jr rs, imm`,
  `jalr imm(rs)`, `lw rd, label`, `lw rd, address`, `sw rs, address`,
  `flw fd, label, rt` and `sw rs, label, rt`. `csrw`/`csrs`/`csrc` take the
  GNU order (`csrw frm, t0`) or the RARS one (`csrw t0, frm`).
* Directives: `.text .data .rodata .bss .section .globl .word .half .byte
  .dword .float .double .ascii .asciz .string .space .zero .align .balign
  .p2align .equ .set .eqv .end` (and their common aliases); `.globl`-style
  directives with no effect are accepted. RARS's `value : count` repeats a
  value (`.word 0 : 12`).
* `.equ`/`.set` define symbols (as in GNU): they may be used before their
  definition, and one set from a label is an address, so a branch to it is
  pc-relative. `.eqv NAME text` substitutes text (as in RARS): every later
  `NAME` is replaced by `text`, which may be a register or a whole operand
  list.
* Operands: numbers (decimal, `0x`, `0b`, octal), character literals,
  labels, `+ - * / % << >> & | ^ ~ ( )` (64-bit), `%hi()` / `%lo()`.
  Registers by number or ABI name, case-insensitive; `#` and `//` comments.
  Commas between instruction operands may be left out (`li a7 4`), as in
  MARS and RARS. Labels may have spaces before the colon (`main :`).
* Layout as in the handout: one flat image in source order from address 0,
  code right after the data. An instruction only needs an even address, so
  after odd-sized data one byte of padding comes first. `li` is always
  `lui` + `addi`, two instructions, whatever the constant (or label), as
  the handout's assembler does it (RARS uses one `addi` for a 12-bit
  constant, so write `addi rd, zero, N` for that). `la` (and `lla`) is
  `lui` + `addi` with the absolute address, as the reference implementation
  assembles it (RARS uses `auipc`). Execution starts at `main`, else
  `_start`, else the first instruction in `.text`.
* Errors give the line and stop; out-of-range immediates are truncated with
  a warning on stderr, as the handout truncated them.

## Syscalls (`ecall`, service number in `a7`)

| a7 | Service | a7 | Service |
|----|---------|----|---------|
| 1 | print int `a0` | 11 | print char `a0` |
| 2 | print float `fa0` (like RARS) | 12 | read char into `a0` |
| 4 | print string at `a0` | 34 | print `a0` in hex (`0x%08x`) |
| 5 | read int into `a0` | 35 | print `a0` in binary (32 digits) |
| 6 | read float into `fa0` | 36 | print `a0` as unsigned |
| 8 | read string (`a0` buffer, `a1` size) | 63 | `read(a0, a1, a2)` from stdin |
| 9 | `sbrk(a0)`, address in `a0` | 64 | `write(a0, a1, a2)` to stdout/stderr |
| 10 | exit | 93 | exit with code `a0` |

The reads take one whole line of input each, as RARS does: read int is
decimal (`010` is 10), read char returns the first character of a line,
read string keeps at most `a1 - 1` characters and adds `\n` when the line
is shorter. Input that is not a number reads as 0 (RARS stops with an
error). Any other service number prints a warning on stderr and is
ignored, as in the handout.

## Batch output

The dump is printed by the reference `ui/`'s `run_batch()`, so it is the
handout's lines and the reference's statistics block, nothing else; what
`app/console.c` adds comes after it, only when asked for.

```
assembled 'prog.s' ok. entry point = 0x00000000
<program output>
                                                    (one blank line)
---------------------------- registers ----------------------------
x0 /zero=0x00000000  x8 /s0  =0x00000000  x16/a6  =0x00000000  x24/s8  =0x00000000
...                                                 (8 rows)
pc = 0x00000038
status = ECALL_EXIT   cycles = 59
  -> <fault message, or "stopped: reached max cycle limit (N)">   (if any)
pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'     (pipeline only)
retired         = 53
CPI             = 1.113
stalls          = 0
forwards        = 26
branches        = 11
mispredicts     = 1
accuracy        = 90.9%
jal             = 10
jalr            = 0
redirects       = 1
squashed        = 2
cycles          = 59 = retired + 4 + 2 x redirects + stalls          (this line and the next four only with --stats)
stall kinds     = raw 0, load-use 0, waw 0, structural 0, serialize 0, precise 0
forwarded from  = EX/MEM 15, MEM/WB 11
EX units        = int 1, fpadd 1, mul 1, div 1 (not pipelined)
pipeline: mode=forward cycles=59 retired=53 stalls=0 flushes=2 CPI=1.113 fwd_ex=15 fwd_mem=11 load_use=0
------------------------- fp registers ----------------------------    (only with --fregs)
f0 /ft0 =0x00000000  ...                            (8 rows)
fcsr =0x00000000  (frm=0  flags: none)
------------------------- pipeline diagram ------------------------    (only with --diagram)
------------------------ memory 0x00000038 --------------------------  (only with --dump-mem)
```

`status` is one of `ECALL_EXIT`, `HALTED` (ebreak), `ILLEGAL_INSTRUCTION`,
`MEM_FAULT` (these two with the `->` message) or `RUNNING` (stopped by
`--max-cycles`); an exit code (`a7 = 93`) is not printed. The example is
`tests/sample1_sum_loop.s --batch --stats --fregs`. The statistics block is
written by `pipeline_format_stats()` into the engine's buffer, exactly as
the reference prints it, lab by lab (the cycles are in the status line):

| Lab | `pipeline =` | Then |
|-----|--------------|------|
| 2 (`--lab 2`) | `5-stage, no hazard handling` | retired, CPI, redirects, squashed |
| 3 (`--lab 3`) | `5-stage, hazard unit 'H'` | retired, CPI, stalls, forwards, redirects, squashed |
| 4, 5 (the default) | `5-stage, hazard unit 'H', predictor 'P'` | retired, CPI, stalls, forwards, branches, mispredicts, accuracy (100.0% with no branches), jal, jalr, redirects, squashed |

`forwards` counts operands forwarded, `ecall`'s `a7` and `a0` included;
`squashed` counts only the instructions redirects throw away (not those
drained after a fault). `--stats` adds the details: where the cycles went,
the stall kinds, where forwards came from, the predictor (labs 2 and 3), the
EX units, and lab sheet 3's summary line (`mode=none`, `mode=stall` or
`mode=forward`), where `flushes` is the cycles lost to redirects (penalty x
redirects). `--pipeline` and `--pipeline-forward` always print the details
(in the lab 4/5 form); with `--pipeline` the same program gives lab sheet 2's
`cycles=108 ... stalls=40 flushes=11`. With `--batch --single-cycle` an
integer program that the handout simulator ran prints byte-for-byte what the
handout printed (checked on the handout's samples), and no statistics block
(`--stats` adds a two-line `single-cycle` block). Every pipeline statistic
counts committed instructions only, so for a program that ends with its exit
`ecall`, `cycles = retired + stalls + flushes + 4`, as the lab sheets
require.

## Testing

```bash
make check                    # every program x 22 configurations, debugger, CLI, sample tests, evaluator
python3 tests/run_tests.py -k fp --quick -v
python3 tests/check_rars.py   # the same expectations checked against RARS
python3 tests/fuzz.py --count 500 --jobs 8
```

Every program in `tests/programs/` states its expected final state in
comments (`# @expect a0=55`, ...). `run_tests.py` runs it under the
single-cycle model, the pipeline with the `stall` and `forward` units and
all seven predictors, with Hennessy & Patterson's latencies (`--latency hp`)
and one unusual setting, two with the 1-cycle mispredict penalty, the
defaults (no options) and lab 3's pipeline (`--lab 3 --hazard forward`,
`--lab 3 --hazard stall`), checks the expectations, and requires all 22 runs
to end in exactly the same state. `check_repl.py` stops the debugger at breakpoints under 21
pipeline configurations and compares with the single-cycle model;
`check_cli.py` checks the command-line details (7 checks: lab sheets 2-5's
reference figures, `--max-cycles`, ...); `check_reference.py` runs the
course's sample tests (`tests/reference/`, 15 programs): each of the 41 runs
with a golden must print exactly the reference implementation's output
(labs 2 and 3 with `--lab N`, labs 4 and 5 as given and with `--lab N`; lab
5's f-register block, which the reference `ui/` no longer prints, through
`--fregs`), and the lab 1 programs must give the course's oracle cycles and
output with `--lab 1` (67 runs); `check_evaluator.py` requires `ui/` to be
the evaluator's `ref_ui/`, builds the way `evaluate.py` does, grades the
sample and the 41 sample-test runs with a golden with `evaluate.py`'s own
parser (42/42 full marks) and runs `evaluate.py` itself on the sample. Lab sheet 4's
`make test` is `make check` here (`make test` is the handout's smoke test).
See `docs/notes/testing.md`.

## Assumptions

Nothing beyond the handout was specified, so these choices were made (each is
explained in `docs/notes/assignment.md`):

* The handout's interface and output format are kept: `./rvsim prog.s
  --batch` prints the same lines, through the course's reference `ui/`
  (unchanged, as the evaluator swaps it in), with the statistics block after
  the status line; anything more (`--stats` details, `--fregs`, ...) comes
  after that, only when asked for.
* Where the lab sheets leave something open, the course's sample tests (the
  reference implementation's outputs, `tests/reference/`) decide (with
  `--lab N` for labs 1-3, [above](#which-lab-a-command-runs)): `ecall` reads
  `a7` and `a0` as source operands (through the hazard unit and forwarding),
  the `stall` unit waits only for producers in EX or MEM (the register file
  is written in the first half of a cycle, so a back-to-back dependence
  costs 2 stall cycles), and the statistics block is the reference's.
* `--batch --single-cycle` is the handout's single-cycle model
  (byte-identical output), the oracle, as lab sheet 4 expects. All models
  give the same final state, so only the cycle count differs, except lab 2's
  pipeline (`none`), which computes with stale operands when a program has
  hazards, as the reference does.
* `--pipeline` is simulator lab sheet 2's pipeline: 3-latch stalling (an
  instruction also waits for a producer in WB), no prediction, branches and
  jumps resolved in EX with a 1-cycle flush, `ecall` reading its registers at
  WB. `--pipeline-forward` adds lab sheet 3's forwarding and load-use
  detection. Both reproduce their sheet's figures.
* Lab sheet 4's pipeline redirects `jal` in IF (pre-decode, a BTB that
  always hits), predicts branch directions with 64-entry tables indexed by
  pc[7:2] (no tags), never predicts `jalr`, and pays 2 cycles per redirect
  from EX. `btfn` treats a branch to itself as forward.
* `--max-cycles` bounds clock cycles, as in the handout and the reference
  `run_batch()`, so a stopped program's state depends on the model.
* Registers start at 0 as in the handout, including `sp`; a stack segment at
  the top of the address space makes pushes from `sp = 0` work.
* Layout, `.align n` (n bytes) and `li` (always `lui` + `addi`, 8 bytes)
  follow the handout, `la` is `lui` + `addi` (an absolute address) as in
  the reference; code starts at an even address (one padding byte after
  odd-sized data), and without `main` execution starts at `_start` or the
  first `.text` instruction.
* The assembler also takes RARS and GNU syntax; syscall numbers, input
  reading and float printing follow RARS; FP results follow the RISC-V spec
  even where RARS 1.6 does not.
* Every EX unit takes 1 cycle, as in lab sheet 5; `--latency hp` gives
  Hennessy & Patterson's (FP add 4, multiply 7, divide 25 unpipelined).
  `fcsr` is read and written in EX, in program order, so it needs no
  forwarding or stall; CSR instructions are not serializing (only `ecall`
  and `ebreak` are). Faults and breakpoints are precise (a fault, or the
  exit `ecall`, restores `fcsr` changed by younger instructions).
* No custom ISA extension, no self-modifying code, process exit code 0.
