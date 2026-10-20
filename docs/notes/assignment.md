# The assignment: what is asked, what was assumed, where it lives

## In short

Build a RISC-V simulator in C on top of the handout `riscv_sim_base`. It will
be tested once, at the end, on 5 hidden test programs. The labs cover the
simulator basics, a pipeline, a hazard detection and forwarding unit, a branch
predictor and an FP operations unit. There is no written specification beyond
the handout code, its README and the codebase manual, so every gap is filled
with an assumption below. The guiding rule: keep everything the handout
defines exactly as it is (interface, output, assembler behaviour) and make the
final architectural state correct under every model and option.

## What we know

* The handout is a single-cycle RV32I simulator with an assembler and a step
  debugger. Its README says labs add files on top of it: a pipeline
  (`pipeline/pipeline_state.*`, `hazard_interface.h`,
  `branch_predictor_interface.h`), forwarding, branch predictors, and ISA
  extensions in `isa/` (M, F and a custom one).
* The lab list we were given: introduction to the simulator basics, add a
  pipeline, add hazard detection and forwarding, add a branch predictor, add
  an FP operations unit.
* Grading: 5 hidden test cases, run once at the end on the finished
  simulator. The handout README calls `--batch` mode the one "for grading
  scripts", so the batch dump is what will most likely be compared: register
  values, the status line and the program's printed output.
* The course handout (part II) lists "Lab tests" as 20% of the grade, held
  in the lab, open book: most likely these test cases.
* Lab sheets 1-5 so far are assembly programming: sheets 1-3 MIPS on MARS
  (basics, floating point, functions, recursion, `sbrk`), sheet 4 RISC-V on
  RARS (RV32IMF programs that read input, allocate with `sbrk` and use
  `flw ft0, label, t0`), sheet 5 RARS's MMIO and bitmap-display tools. A
  test program is therefore likely written RARS-style: `.data` before
  `.text`, `.asciz` strings, `.float` constants, pseudo-instructions,
  syscalls that read input.
* The lectures follow Patterson & Hennessy (*Computer Organization and
  Design*): the 5-stage pipeline with the EX/MEM and MEM/WB forwarding
  conditions of chapter 4.

## Assumptions

Each assumption, and why it was made.

### Interface and output

1. **The command line and batch output stay as in the handout.** `./rvsim
   prog.s --batch [--max-cycles N] [--mem-size N]` works unchanged and prints
   the same lines in the same format. New information (FP registers,
   statistics, the `--diagram` chart, memory dumps) is printed only after the
   status line. *Why:* a grading script written for the handout's format
   keeps working.
2. **The single-cycle model is kept and is byte-identical to the handout.**
   `--single-cycle` on the handout samples prints exactly what the original
   simulator prints, cycle counts included. *Why:* it is the reference every
   other model is checked against, and a safe fallback.
3. **The default model is the pipeline with forwarding and the 2-bit
   predictor.** *Why:* the labs replace the single-cycle executor with a
   pipeline, so the finished simulator runs pipelined. Every model reaches
   the same final state (checked by the test suite), so the default only
   changes the `cycles =` value and adds the statistics block.
4. **Cycle counts are not expected to match anyone else's.** They depend on
   design choices (where branches resolve, unit latencies) that were never
   specified. Registers, memory, status and output do not.
5. **`--max-cycles N` bounds the number of instructions** (default
   1,000,000, as in the handout). In the single-cycle model one instruction
   is one cycle, exactly the handout's loop. The pipeline issues at most N
   instructions, lets them finish, and stops with status `RUNNING` and `pc`
   at the next instruction. *Why:* counting clock cycles would stop a long
   program early in the pipeline (its CPI is above 1), so a program the
   handout finishes might not finish here; and a stop at an arbitrary clock
   edge would leave a state that depends on timing. Now a program stopped by
   the limit ends in the same state in every model.
6. **The process exit code is 0 after any run**, even after a fault or an
   exit with a non-zero code (that code is printed instead). *Why:* the
   handout does the same, and a non-zero exit could make a script treat a
   correct run as a crash. Only a usage error or an assembly error exits
   with 1, as in the handout.

### Machine state and memory

7. **Every register starts at 0, `sp` and `gp` included**, as in the handout.
   *Why:* the register dump of any program that does not set `sp` stays
   identical to the handout's.
8. **A 1 MB stack segment covers the top of the 32-bit address space**
   (`0xFFF00000`-`0xFFFFFFFF`). Since `sp` starts at 0, the first push
   (`addi sp, sp, -16`) lands at `0xFFFFFFF0`, inside it. *Why:* programs
   that use the stack without setting `sp` work, without changing the
   initial register values. In the handout they faulted.
9. **Main memory is 1 MB at address 0** (`--mem-size` changes it). Any other
   address faults with `MEM_FAULT`, as in the handout. RARS's fixed
   addresses (`.data` at `0x10010000`, MMIO at `0xFFFF0000`) are not mapped,
   so the bitmap and keyboard programs of lab sheet 5 do not run.
10. **Misaligned loads and stores are allowed**, as in the handout (RARS
    faults on them).
11. **FP registers start at +0.0** and `fcsr` at 0 (round to nearest even, no
    flags). The FP block is printed only if an FP or `fcsr` instruction ran.

### Assembler

12. **Layout follows the handout: one flat image in source order from
    address 0.** `.text`/`.data` do not move anything. *Why:* addresses
    (and so any register holding one) then match the handout's.
13. **An instruction starts at an even address.** After data of odd size the
    assembler adds one byte of padding (a label in front of the instruction
    moves with it); otherwise code goes right after the data, even 2 bytes
    past a word boundary, exactly where the handout puts it. *Why:* the
    handout runs code at 2 mod 4 without trouble, so moving it would change
    every code address in its output (the entry point line, `ra`, the final
    `pc`). Code at an odd address is different: `jalr` clears bit 0, so a
    return lands one byte short and the handout's run breaks. A label waiting
    in `.data` when `.text` comes stays where it is, so `msg_end - msg` still
    measures the data.
14. **Entry point: `main`, else `_start`, else the first instruction in
    `.text`, else 0.** The handout used `main` or 0. A `main` at an odd
    address (a data label) is skipped. *Why:* RARS-style programs often put
    `.data` first and have no `main` (the handout would execute their data),
    and `_start` is the GNU convention.
15. **`.align n` pads to a multiple of n bytes**, the handout's documented
    meaning. GNU and RARS read it as 2^n, and lab sheet 3 teaches that
    meaning for MARS (`.align 2` is 4 bytes). The handout's README and
    assembler both say n bytes, and the hidden tests were most likely checked
    on a simulator built from the handout, so its meaning is kept. `.balign
    n` (n bytes) and `.p2align n` (2^n) are there for the unambiguous forms.
    `.word` and friends are not aligned automatically (RARS aligns them).
16. **`li` is always `lui` + `addi` (8 bytes)**, as in the handout, so code
    addresses match its layout. `la` is `auipc` + `addi`; `call` and `tail`
    are a single `jal` (the whole memory is in range). Every other
    pseudo-instruction has RARS's size, including `lw rd, address` with a
    12-bit constant address (one instruction off `x0`).
17. **The assembler also accepts RARS's and GNU's syntax** on top of the
    handout's: RARS's pseudo-instructions (`sgt`, `fgt.s`, `b`, `sext.b`,
    `frsr`, ...), both operand orders of `csrw`/`csrs`/`csrc`, operands
    separated by spaces instead of commas (`li a7 4`, as MARS and RARS allow),
    `value : count` repetition, `label :`, GNU's `unimp`, `fence.tso`,
    `.end` and fence sets. *Why:* the labs use RARS, so a test may be written
    for it. None of it changes the meaning of a program the handout accepts.
18. **`.eqv` substitutes text, as RARS documents it; `.equ` and `.set`
    define symbols, as in GNU.** `.eqv CTR t2` makes every later `CTR` read
    `t2`. A `.equ` constant may be used before its definition (pass 1 walks
    the source until every value has settled), and one set from a label is an
    address, so a branch to it is pc-relative.
19. **Out-of-range immediates are truncated with a warning on stderr**, as
    the handout truncated them silently. Anything else wrong is an assembly
    error with the line number; no input crashes or hangs the assembler.

### ISA and syscalls

20. **Syscall numbers and the float format follow RARS**, the simulator the
    labs use. 1 and 10 are the handout's two services; RARS adds print float,
    string, char, hex, binary, unsigned, reads, `sbrk` and exit with a code.
    Unknown services warn and are ignored, as in the handout. Double
    precision (services 3 and 7) is not there, as RV32F has no doubles.
21. **Input is read a whole line at a time, as in RARS.** Read int is
    decimal (`010` is 10), read char returns the first character of a line,
    read string keeps at most `a1 - 1` characters (adding `\n` if the line
    is shorter). Where RARS stops with an error (a line that is not a
    number), the simulator reads 0 and carries on.
22. **FP results follow the RISC-V spec (IEEE 754-2008), not RARS where
    RARS 1.6 differs.** RARS rounds `fcvt` ties away from zero, compares
    infinities wrongly in `flt`/`fle`, misses the invalid flag for
    `inf * 0 + qNaN` and detects tininess before rounding.
    `tests/programs/README.md` lists each case.
23. **FP instructions default to the dynamic rounding mode (`dyn`)**, like
    RARS and GNU, so `frm` decides.
24. **`ebreak` stops the machine with status `HALTED`.** There is no
    debugger to trap to. (The handout decoded `ebreak` as `ecall`.)
25. **CSRs: `fflags`, `frm`, `fcsr`, and the read-only `cycle`, `time`,
    `instret` counters** (and their high halves). `time` reads the cycle
    count. Anything else, or writing a counter, is an illegal instruction.
26. **An invalid rounding mode (5, 6, or `dyn` with `frm` 5-7) is an
    illegal instruction**, as the spec says.
27. **No custom ISA extension.** The handout README mentions a
    custom-extension lab, but it is not in the lab list, and a hidden test
    cannot use an instruction it does not know about.

### Pipeline

28. **The pipeline is the classic in-order 5-stage IF, ID, EX, MEM, WB.**
    The register file is written in the first half of a cycle and read in the
    second.
29. **Branches and `jalr` resolve in EX; a misprediction costs 2 cycles.**
    Branch and `jal` targets are taken from the instruction bits at fetch
    (as if a branch target buffer always hit). `jalr` targets come from a
    register, so they are predicted as `pc + 4`.
30. **Functional units follow Hennessy & Patterson, Appendix C:** integer 1
    cycle; FP add/convert/compare 4 cycles, pipelined; multiply (integer, FP,
    fused) 7 cycles, pipelined; divide and square root (integer and FP) 25
    cycles, not pipelined. `--latency` changes them (1 to 32 cycles).
31. **One instruction per cycle can leave EX.** Two instructions that would
    finish in the same cycle cause a structural stall; WAW hazards stall so
    a fast instruction never overtakes a slow one that writes the same
    register.
32. **`ecall`, `ebreak` and CSR instructions serialize:** they start only
    when nothing older is executing, and nothing younger starts until they
    have committed. They read and write architectural state directly.
33. **Faults are precise, for any latencies.** A fault becomes visible only
    when the faulting instruction reaches WB; younger instructions are
    discarded and older long-latency ones finish first. Wrong-path
    instructions never fault. No instruction may finish EX before an older
    load or store that can still fault (a `precise` stall; it only happens
    with `--latency int=3` or more).
34. **Debugger breakpoints are precise too.** In the pipeline, `run` holds the
    instruction at a breakpoint in ID until everything older has committed,
    so the state shown is the single-cycle model's at that point. `step`
    counts clock cycles in the pipeline and instructions in the single-cycle
    model.
35. **Branch predictor tables have 1024 entries**, indexed by pc bits
    [11:2]. 2-bit counters start weakly not taken; gshare keeps 10 bits of
    global history, updated when a branch resolves.
36. **Not modelled:** caches, virtual memory, traps and interrupts (a fault
    stops the machine), compressed and double-precision instructions, and
    self-modifying code (instructions already fetched are not fetched again
    after a store to them; `fence.i` is a no-op).

## Deliverables and where they are

| Topic | Files | Notes |
|-------|-------|-------|
| Simulator basics | `core/`, `isa/rv32i_base.c`, `assembler/`, `ui/`, `main.c` | [01-simulator-basics.md](01-simulator-basics.md) |
| Pipeline | `pipeline/pipeline_state.*`, `pipeline/pipeline_stages.c`, `pipeline/pipeline_diagram.c`, `machine.c` | [02-pipeline.md](02-pipeline.md) |
| Hazard detection and forwarding | `pipeline/hazard_interface.h`, `hazard_common.c`, `hazard_naive.c`, `hazard_forwarding.c` | [03-hazards-forwarding.md](03-hazards-forwarding.md) |
| Branch predictor | `pipeline/branch_predictor_interface.h`, `branch_predictor*.c` | [04-branch-prediction.md](04-branch-prediction.md) |
| FP operations unit | `isa/rv32f.c`, `isa/zicsr.c`, `core/csr.c`, `pipeline/functional_units.*` | [05-floating-point.md](05-floating-point.md) |
| RV32M | `isa/rv32m.c` | [01-simulator-basics.md](01-simulator-basics.md) |
| Tests | `tests/` | [testing.md](testing.md) |
