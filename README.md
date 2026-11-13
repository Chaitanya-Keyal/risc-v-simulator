# CS F342 Computer Architecture - RISC-V Simulator

A RISC-V simulator in C, built on the course's `riscv_sim_base` handout. It
assembles RV32IMF assembly and runs it either one instruction per cycle or on
a 5-stage pipeline with hazard detection, forwarding, branch prediction and
floating point (1-cycle units as in lab sheet 5, or multi-cycle ones with
`--latency hp`). Both models end every program in the same architectural
state; only the timing differs (lab 2's pipeline, which has no hazard
handling, is the exception, as in the course's reference implementation).
The command line picks the lab ([which lab a command runs](#which-lab-a-command-runs)):
`--batch --predictor P` is lab 5's pipeline (forwarding, predictor P,
2-cycle mispredicts, lab sheet 5's 1-cycle EX units and `fcsr` in EX),
`--batch --hazard H` lab 3's (no prediction), plain `--batch` lab 2's (no
hazard handling), `--batch --single-cycle` the handout's single-cycle engine
(the reference), `--pipeline` the stalling pipeline of lab sheet 2 and
`--pipeline-forward` the forwarding pipeline of lab sheet 3. Every run of
the course's sample tests (`tests/reference/`) prints exactly the reference
implementation's output, and lab sheets 2-4's figures still hold
(`docs/notes/labs.md`).

**To build, run the demo or run the tests, see [RUNNING.md](RUNNING.md).**

The handout exactly as it was given is the first commit of this repository
(`chore: import the base simulator handout as given`), so `git diff` against
it shows every change. Longer explanations are in `docs/notes/` (start with
`docs/notes/README.md`).

## Layout

```
main.c, machine.c/.h     command line, ISA registration, picks the execution model
core/                    the engine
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
ui/cli_display.c/.h      register/memory/status display, step debugger, batch mode
tests/                   handout samples, lab sheet programs, 150 annotated programs, debugger scenarios (repl/),
                         the course's sample tests with the reference's outputs (reference/),
                         run_tests.py, check_repl.py, check_cli.py, check_reference.py, check_rars.py, fuzz.py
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
make check          # full regression suite: every program x 22 configurations, debugger, CLI, sample tests
make fuzz           # 200 random programs, every configuration (and RARS, if installed)
make format         # clang-format the C code, ruff format the Python
make format-check   # fail if anything is not formatted
make dist           # risc-v-simulator.tar.gz: every committed file, for submission
make run PROG=tests/sample1_sum_loop.s        # batch run (from the handout)
make memcheck PROG=tests/sample1_sum_loop.s   # under valgrind, if installed
make clean
```

## Run

```bash
./rvsim tests/t1_counted_loop.s --batch --lab 4    # lab sheet 4: forward, 2bit: 45 cycles, 2 mispredicts
./rvsim tests/t1_counted_loop.s --batch --predictor btfn   # another predictor (lab 5): 43 cycles
./rvsim tests/t1_counted_loop.s --batch --hazard forward   # lab 3, no prediction: 59 cycles
./rvsim tests/reference/lab2_pipeline/p3_kernel.s --batch  # lab 2, no hazard handling: 762 cycles
./rvsim tests/sample1_sum_loop.s --batch           # has hazards, so the single-cycle run (53 cycles)
./rvsim tests/sample1_sum_loop.s --batch --single-cycle    # the handout's output, byte for byte
./rvsim tests/sample1_sum_loop.s --pipeline        # lab sheet 2, stalling: 108 cycles, 40 stalls, 11 flushes
./rvsim tests/sample1_sum_loop.s --pipeline-forward   # lab sheet 3, forwarding: 68 cycles, 0 stalls
./rvsim docs/examples/hazards.s --batch --trace    # (FP: lab 5) one line per cycle: the pc in each stage
./rvsim docs/examples/hazards.s --batch --diagram  # instruction x cycle chart
./rvsim tests/sample1_sum_loop.s                   # interactive step debugger (lab 5's pipeline)
./rvsim tests/sample1_sum_loop.s --single-cycle    # interactive step debugger, single-cycle
echo 5 | ./rvsim prog.s --batch                    # a program that reads input
```

### Which lab a command runs

The course's reference implementation is a different program in each lab,
and the same command line means different things in them (plain `--batch`
is the single-cycle model in lab 1 and a pipeline without hazard handling in
lab 2; `--hazard forward` has no predictor in lab 3 and the 2-bit one in lab
5). So the options pick the lab (`pick_lab()` and `apply_lab()` in
`main.c`), the first row that fits:

| Command line | Lab | What runs |
|--------------|-----|-----------|
| `--lab N` (1-5) | N | lab N's model and defaults |
| `--single-cycle`, `--pipeline`, `--pipeline-forward` | - | the single-cycle model, lab sheets 2 and 3's pipelines |
| `--predictor P`, or a program that uses FP | 5 | hazard unit `forward`, predictor P (default `2bit`) |
| `--hazard H` alone (integer program) | 3 | hazard unit H, no prediction (`static-nt`, no BTB, so `jal` also costs 2 cycles) |
| plain `--batch` | 2 | hazard unit `none` (no stalls, no forwarding, stale reads possible), `static-nt`, 2-cycle redirects; or the single-cycle model (below) |
| anything else: the debugger (no `--batch`), `--model pipeline` | 5 | `forward`, `2bit` |

Lab 1 also runs plain `--batch`, on the single-cycle handout, and its
programs are not written for a pipeline without hazard handling. So plain
`--batch` first runs the program on the lab 2 pipeline with its output held
back and the input it reads recorded; if any committed instruction computed
with a stale operand, the program runs again on the single-cycle model (same
input) and that run is shown instead. Plain
`--batch` therefore never shows wrong registers; `--lab 2` or `--hazard
none` show the stale results, as the reference does. Options given
explicitly (`--hazard`, `--predictor`, `--single-cycle`, ...) still win over
a lab's defaults; `--trace`, `--diagram`, `--stats`, `--latency` and
`--mispredict-penalty` do not pick a lab.

Debugger commands: `step [n]` (cycles), `run`, `regs`, `fregs`, `mem <addr>
<len>`, `break <addr>`, `clearbreak <addr>`, `status`, `stats`, `pipe` (what
each stage held in the last cycle), `help`, `quit`. `run` stops before the
instruction at a breakpoint, with everything before it done: in the pipeline
that instruction waits in ID until every older one has committed, so the
state shown is the single-cycle model's.

| Option | Meaning | Default |
|--------|---------|---------|
| `--batch` | run to completion without interaction, then dump the state | interactive |
| `--max-cycles N` | stop after N instructions (batch mode); the pipeline issues N and lets them finish, so every model stops in the same state | 1000000 |
| `--mem-size N` | main memory size in bytes | 1048576 (1 MB) |
| `--lab N` | behave as lab N's reference simulator (1-5), [above](#which-lab-a-command-runs) | picked from the options |
| `--model pipeline\|single` | execution model | the lab's (`single` for lab 1) |
| `--single-cycle` | same as `--model single` (the reference) | |
| `--pipeline` | lab sheet 2's pipeline in batch mode: `--hazard stall --predictor static-nt --mispredict-penalty 1`, but with the sheet's 3-latch stalling (also waits for a producer in WB) and `ecall` reading `a7`/`a0` at WB, and always with the `--stats` details (sample1: 108 cycles, against 98 with those three options alone) | |
| `--pipeline-forward` | lab sheet 3's: the same with `--hazard forward` (forwarding and load-use detection) | |
| `--hazard none\|stall\|forward` | pipeline hazard unit (`naive`/`forwarding` are old names for the last two) | `none` in lab 2, else `forward` |
| `--predictor NAME` | branch predictor: lab sheet 4's `not-taken`, `btfn`, `1bit`, `2bit`, and `static-nt` (no BTB: `jal` too waits for EX), `static-t`, `gshare`; `--bp` is the same | `static-nt` in labs 2 and 3, else `2bit` |
| `--mispredict-penalty 2\|1` | cycles a redirect from EX costs: 2 (IF and ID squashed) or 1 (target fetched in the same cycle) | 2 (1 with `--pipeline*`) |
| `--latency U=N,...` | EX latency (1-32 cycles) of a unit: `int`, `fpadd`, `mul`, `div`; `--latency hp` is Hennessy & Patterson's `fpadd=4,mul=7,div=25` | 1 each |
| `--trace` | print what every stage does each cycle | off |
| `--diagram` | after the run, print the pipeline diagram (instruction x cycle) of the first 32 instructions | off |
| `--stats` | print statistics; the pipeline always prints its block, `--stats` adds the details (and `--pipeline*` always do) | off |
| `--dump-mem ADDR LEN` | print a memory range after the run (repeatable) | |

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
  after odd-sized data one byte of padding comes first. `li` with a constant
  that fits in 12 bits is one `addi` (as in RARS), otherwise (or with a
  label) `lui` + `addi`. `la` (and `lla`) is `lui` + `addi` with the
  absolute address, as the reference implementation assembles it (RARS uses
  `auipc`). Execution starts at `main`, else `_start`, else the first
  instruction in `.text`.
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

The lines the handout printed are unchanged. As in the reference
implementation, the FP registers (only for a program that used FP) come
between the x registers and `pc`, and the statistics after the status line.

```
assembled 'prog.s' ok. entry point = 0x00000000
<program output>
                                                    (one blank line)
---------------------------- registers ----------------------------
x0 /zero=0x00000000  x8 /s0  =0x00000000  x16/a6  =0x00000000  x24/s8  =0x00000000
...                                                 (8 rows)
------------------------- fp registers ----------------------------    (only if FP was used)
f0 /ft0 =0x00000000  ...                            (8 rows)
fcsr =0x00000001  (frm=0  flags: NX)
pc = 0x00000038
status = ECALL_EXIT   cycles = 59
  -> <fault message, exit code, or "stopped: reached max cycle limit">   (if any)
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
------------------------- pipeline diagram ------------------------    (only with --diagram)
------------------------ memory 0x00000038 --------------------------  (only with --dump-mem)
```

`status` is one of `ECALL_EXIT`, `HALTED` (ebreak), `ILLEGAL_INSTRUCTION`,
`MEM_FAULT` or `RUNNING` (stopped by `--max-cycles`). The example is
`tests/sample1_sum_loop.s --batch --lab 5 --stats`. The statistics block is
the reference implementation's, lab by lab, with nothing added (the cycles
are in the status line):

| Lab | `pipeline =` | Then |
|-----|--------------|------|
| 2 | `5-stage, no hazard handling` | retired, CPI, redirects, squashed |
| 3 | `5-stage, hazard unit 'H'` | retired, CPI, stalls, forwards, redirects, squashed |
| 4, 5 | `5-stage, hazard unit 'H', predictor 'P'` | retired, CPI, stalls, forwards, branches, mispredicts, accuracy (100.0% with no branches), jal, jalr, redirects, squashed |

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
make check                    # every program x 22 configurations, debugger, CLI and sample tests
python3 tests/run_tests.py -k fp --quick -v
python3 tests/check_rars.py   # the same expectations checked against RARS
python3 tests/fuzz.py --count 500 --jobs 8
```

Every program in `tests/programs/` states its expected final state in
comments (`# @expect a0=55`, ...). `run_tests.py` runs it under the
single-cycle model, the pipeline with the `stall` and `forward` units and
all seven predictors, with Hennessy & Patterson's latencies (`--latency hp`)
and one unusual setting, two with the 1-cycle mispredict penalty, and the
labs' own command lines (plain `--batch`, `--hazard forward`, `--hazard
stall`), checks the expectations, and requires all 22 runs to end in exactly
the same state. `check_repl.py` stops the debugger at breakpoints under 21
pipeline configurations and compares with the single-cycle model;
`check_cli.py` checks the command-line details and lab sheets 2-4's
reference figures; `check_reference.py` runs the course's sample tests
(`tests/reference/`, 15 programs): each of the 41 runs with a golden must
print exactly the reference implementation's output, also with `--lab N`,
and the lab 1 programs must give the course's oracle cycles and output (88
runs). Lab sheet 4's `make test` is `make check` here (`make test` is the
handout's smoke test). See `docs/notes/testing.md`.

## Assumptions

Nothing beyond the handout was specified, so these choices were made (each is
explained in `docs/notes/assignment.md`):

* The handout's interface and output format are kept: `./rvsim prog.s
  --batch` prints the same lines; the FP registers come before `pc` and the
  statistics after the status line, as the reference implementation prints
  them.
* Where the lab sheets leave something open, the course's sample tests (the
  reference implementation's outputs, `tests/reference/`) decide: the
  options pick the lab ([above](#which-lab-a-command-runs)), `ecall` reads
  `a7` and `a0` as source operands (through the hazard unit and forwarding),
  the `stall` unit waits only for producers in EX or MEM (the register file
  is written in the first half of a cycle, so a back-to-back dependence
  costs 2 stall cycles), and the statistics block is the reference's.
* `--batch --single-cycle` is the handout's single-cycle model
  (byte-identical output), the oracle, as lab sheet 4 expects. All models
  give the same final state, so only the cycle count differs, except lab 2's
  pipeline (`none`), which computes with stale operands when a program has
  hazards, as the reference does; plain `--batch` then shows the
  single-cycle run.
* `--pipeline` is simulator lab sheet 2's pipeline: 3-latch stalling (an
  instruction also waits for a producer in WB), no prediction, branches and
  jumps resolved in EX with a 1-cycle flush, `ecall` reading its registers at
  WB. `--pipeline-forward` adds lab sheet 3's forwarding and load-use
  detection. Both reproduce their sheet's figures.
* Lab sheet 4's pipeline redirects `jal` in IF (pre-decode, a BTB that
  always hits), predicts branch directions with 64-entry tables indexed by
  pc[7:2] (no tags), never predicts `jalr`, and pays 2 cycles per redirect
  from EX. `btfn` treats a branch to itself as forward.
* `--max-cycles` bounds instructions, so a program gets the same budget, and
  stops in the same state, in every model.
* Registers start at 0 as in the handout, including `sp`; a stack segment at
  the top of the address space makes pushes from `sp = 0` work.
* Layout and `.align n` (n bytes) follow the handout, `li` follows RARS (4
  bytes for a 12-bit constant, else 8), `la` is `lui` + `addi` (an absolute
  address) as in the reference; code starts at an even address (one
  padding byte after odd-sized data), and without `main` execution starts at
  `_start` or the first `.text` instruction.
* The assembler also takes RARS and GNU syntax; syscall numbers, input
  reading and float printing follow RARS; FP results follow the RISC-V spec
  even where RARS 1.6 does not.
* Every EX unit takes 1 cycle, as in lab sheet 5; `--latency hp` gives
  Hennessy & Patterson's (FP add 4, multiply 7, divide 25 unpipelined).
  `fcsr` is read and written in EX, in program order, so it needs no
  forwarding or stall; CSR instructions are not serializing (only `ecall`
  and `ebreak` are). Faults and breakpoints are precise (a fault restores
  `fcsr` changed by younger instructions).
* No custom ISA extension, no self-modifying code, process exit code 0.
