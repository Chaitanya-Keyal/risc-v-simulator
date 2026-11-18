# The assignment: what is asked, what was assumed, where it lives

## In short

Build a RISC-V simulator in C on top of the handout `riscv_sim_base`. It will
be tested once, at the end, on 5 hidden test programs. The labs cover the
simulator basics, a pipeline, a hazard detection and forwarding unit, a branch
predictor and an FP operations unit. There is no written specification beyond
the handout code, its README and the codebase manual, so every gap is filled
with an assumption below. The guiding rule: follow the lab sheets where they
are specific (they win over the handout where the two differ, as for the
default model), keep everything else the handout defines as it is
(interface, output format, assembler behaviour), and make the final
architectural state correct under every model and option.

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
* Simulator lab sheet 2 (week 7) builds the pipeline on the handout and
  fixes its interface and timing: `./rvsim prog.s --batch` is the
  single-cycle reference, `./rvsim prog.s --pipeline` the pipeline, the two
  must leave identical registers and retire the same number of instructions,
  and the counters must satisfy `cycles = retired + stalls + flushes + 4`.
  It gives reference figures for "naive 3-latch stalling, branches resolved
  in EX" (sample1: 108 cycles, 40 stalls, 11 flushes) and allows stalls and
  flushes to differ "if you made a defensible design choice". labs.md maps
  it to this code.
* Simulator lab sheet 3 (after the midsem) adds the hazard detection unit,
  forwarding and load-use detection: `--pipeline` stays the stalling
  pipeline and `--pipeline-forward` is the forwarding one, with reference
  figures for both (sample1 forwarding: 68 cycles, 0 stalls, 13 + 11
  forwards) and one summary line in a fixed format. Its appendix says the
  course's test harness cross-checks programs against RARS.
* Simulator lab sheet 4 adds branch prediction and moves the defaults: plain
  `./rvsim prog.s --batch` is now the pipeline with forwarding and the 2-bit
  predictor, `--single-cycle` the oracle, `--predictor
  not-taken|btfn|1bit|2bit` and `--hazard stall|forward` select the units.
  A mispredict found in EX costs 2 cycles, `jal` is free (pre-decoded in IF)
  and `jalr` costs 2 cycles every time. It gives cycle and mispredict tables
  for four programs (`t1`-`t4`) and requires the identity `cycles = retired
  + 4 + 2 x redirects + stalls`.
* Simulator lab sheet 5 adds RV32F through the ISA registry, with no
  change to the pipeline: every instruction (FP included) spends one cycle
  in EX, `fcsr` is read and written in EX in program order (so it needs no
  forwarding and no stall), and the batch dump ends with `fcsr
  =0x00000001 (frm=0 flags: NX)`. It gives figures for four FP programs
  under both hazard units, lists the IEEE special cases, and names four
  places where RARS 1.6 deviates from the spec (the spec wins).
* The course's sample tests (received 2026-11-13, now `tests/reference/`):
  three programs per lab with the reference simulator's complete output for
  every run, and a table of cycle counts. They are what the hidden tests
  will look like, and where they differ from the lab sheets they win
  (labs.md, "The reference implementation's tests"): lab 2 has no hazard
  handling, the stall unit does not wait for WB, `ecall` reads `a7` and
  `a0` through the hazard unit, every lab has its own statistics block.
* The evaluation (announced 2026-11-18; the student package is in
  `tests/evaluator/`): MOSS for code similarity, then the course's
  `evaluate.py` on a zip `FA_<ID1>_<ID2>.zip`. It replaces `ui/` with the
  course's reference `ui/` (which needs `core/sim_engine.h`), runs `make`,
  then `./rvsim prog.s --batch <RUN options>` on 5 hidden programs, and
  scores the registers `x1`-`x31`, `pc` and the counters `cycles, retired,
  stalls, branches, mispredicts, jal, jalr, redirects, squashed`. The
  defaults are `--hazard forward --predictor 2bit`, and a test may use any
  `--hazard`/`--predictor` combination or `--single-cycle`. Deadline:
  2026-11-21.

## Assumptions

Each assumption, and why it was made.

### Interface and output

1. **The batch output is the course's reference `ui/`'s.** `ui/` is that
   `ui/`, byte for byte (the evaluator swaps it in anyway), and batch mode
   prints through its `run_batch()`: the x registers and `pc`, the status
   line, then the engine's statistics block, which `pipeline_format_stats()`
   writes exactly as the reference does. Anything else (`--stats` details,
   `--fregs`, `--diagram`, memory dumps) comes after it, only when asked
   for. *Why:* the final evaluation reads this output, built with that
   `ui/`.
2. **Every option is independent; the defaults are `--hazard forward
   --predictor 2bit`.** That is the finished simulator the evaluator runs.
   `--single-cycle` is the oracle. `--lab N` reproduces a lab's own
   reference simulator for the course's per-lab sample tests: 1 the
   single-cycle model, 2 no hazard handling and no predictor, 3 no
   predictor, each with its lab's statistics block; options given
   explicitly still win. *Why:* the evaluator's README says so, and its
   sample and all 42 gradable sample-test runs get full marks this way. (An
   earlier version guessed the lab from the options and ran a trial lab 2
   run behind plain `--batch`; the evaluator's rules replaced that.)
3. **`--pipeline` is lab sheet 2's pipeline (naive stalling, no
   prediction, 1-cycle flushes) and `--pipeline-forward` lab sheet 3's
   (the same with forwarding and load-use detection).** `--predictor NAME`
   (also `--bp`) and `--hazard stall|forward` select the units, and given
   alongside `--pipeline` they win over its defaults. These two keep the
   sheets' own timing (stalls that also wait for WB, 1-cycle flushes,
   `ecall` reading its registers at WB), which the reference simulator does
   not use. *Why:* these are the sheets' commands, and their published
   figures are reproduced exactly. Every configuration except `--hazard
   none` reaches the same final state (checked by the test suite), so the
   choice only changes timing.
4. **Cycle counts follow the reference's sample tests, then the lab
   sheets.** Where the two disagree (lab 2's hazard handling, the stall
   rule, `ecall`'s operands) the sample tests win and the sheets' rules
   stay behind `--pipeline`/`--pipeline-forward`. Registers, memory, status
   and output never depend on timing, except with `--hazard none`, which
   computes wrong values on purpose, as the reference does.
5. **`--max-cycles N` bounds the number of clock cycles** (default
   1,000,000, as in the handout), in either model: the reference `ui/`'s
   `run_batch()` stops when the cycle count reaches it, with status
   `RUNNING` and "-> stopped: reached max cycle limit (N)". In the
   single-cycle model a cycle is one instruction; in the pipeline the state
   at the limit depends on timing. *Why:* the handout and the reference
   `ui/` do it this way. (An earlier version counted instructions, so that
   every model stopped in the same state.)
6. **The process exit code is 0 after any run**, even after a fault or an
   exit with a non-zero code (that code is printed instead). *Why:* the
   handout does the same, and a non-zero exit could make a script treat a
   correct run as a crash, and the course's evaluator scores a run that
   exits with an error as 0%. So a bad option (a misspelt name, or the
   words of a comment left on a test's `# RUN:` line, which the evaluator
   passes on) is only a warning on stderr, and the run goes on with the
   defaults. Only a missing program or an assembly error exits with 1.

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
16. **`li` is always `lui` + `addi`, two instructions**, whatever the
    constant (or label), as in the handout's assembler. *Why:* the
    reference implementation was built on the handout, and its `la` is
    `lui` + `addi` too. An earlier version used RARS's single `addi` for a
    constant that fits in 12 bits, on the strength of lab sheet 4's 37
    instructions for `t1_counted_loop.s`; but that count is equally
    explained by the course's habit of writing small constants as `addi rd,
    zero, N`, which every course program does, and the evaluator's hidden
    tests are most likely written the same way. Against RARS, each small
    `li` is one instruction more (more cycles, and code after it sits 4
    bytes later, which only a code address such as `ra` shows); other
    register results are the same. `la` is `lui` + `addi` (the absolute
    address), as the reference assembles it; `call` and `tail` are a single
    `jal` (the whole memory is in range). Every other pseudo-instruction has
    RARS's size, including `lw rd, address` with a 12-bit constant address
    (one instruction off `x0`).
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
    `tests/programs/README.md` lists each case. Lab sheet 5 lists four of
    them (sNaN arithmetic, `fmadd.s(inf, 0, qNaN)`, `fcvt.w.s` ties,
    `fcvt.wu.s` of a negative) and says the same: trust the spec.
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
    second. The stall unit waits while a producer is in EX or MEM, so a
    back-to-back dependence costs 2 cycles, as in the reference;
    `--pipeline` keeps lab sheet 2's "3-latch" rule (WB too, 3 cycles). The
    `none` unit (lab 2) neither stalls nor forwards.
29. **Branches and jumps resolve in EX, and a redirect costs 2 cycles**
    (lab sheet 4): the instructions in IF and ID are squashed and IF fetches
    the right address in the next cycle. `--pipeline` and
    `--pipeline-forward` keep lab sheets 2 and 3's 1-cycle flush (IF fetches
    the right address in the same cycle), because their figures need it
    (`sample1`: 108 = 53 + 40 + 11 + 4); `--mispredict-penalty 1|2` picks
    either anywhere. Labs 2 and 3 have no predictor (`static-nt`). Branch and `jal` targets come from the instruction
    bits at fetch (as if a branch target buffer always hit), so `jal` is
    free; `jalr` targets come from a register, so they are predicted as
    `pc + 4`. `static-nt` stands for no prediction hardware at all: IF
    always fetches `pc + 4`, so every taken branch and every jump redirects.
30. **Every EX unit takes 1 cycle by default, FP and M included**, as in lab
    sheet 5's pipeline (its `t1_fp_arith.s` takes 36 + 4 + 1 cycles).
    Multi-cycle units are kept as an option: `--latency hp` is Hennessy &
    Patterson's Appendix C (FP add/convert/compare 4 cycles, pipelined;
    multiply, integer, FP and fused, 7, pipelined; divide and square root
    25, not pipelined), and `--latency U=N,...` sets single units (1 to
    32 cycles). The test suite runs every program with `hp` and with an
    unusual setting too.
31. **One instruction per cycle can leave EX.** With multi-cycle units, two
    instructions that would finish in the same cycle cause a structural
    stall, and WAW hazards stall so a fast instruction never overtakes a
    slow one that writes the same register. With the default 1-cycle units
    neither can happen.
32. **`fcsr` lives in EX; `ecall` and `ebreak` run at WB.** The CSR
    instructions run in EX in program order, like any other instruction
    (operands forwarded, rd written in WB), and FP flags are ORed into
    `fcsr` in EX, as lab sheet 5 specifies: nothing waits for a CSR
    instruction. Our one addition: when an older instruction faults after a
    younger one has changed `fcsr`, the fault restores the `fcsr` the
    oldest younger instruction found, so faults stay precise. `instret`
    read in EX counts older instructions still in flight, so it equals the
    single-cycle value. `ecall` reads `a7` and `a0` as source operands, in
    ID and through forwarding like any instruction (they count as
    forwards, and can stall), and its handler runs in WB with those
    values, as in the reference. `ecall` and `ebreak` start only when
    nothing older is still in a functional unit, and younger instructions
    keep moving behind them. An instruction that reads `a0` or `fa0` waits
    for an older `ecall` that writes it (read int, read float, sbrk, read
    char, read, write: the service is the `a7` the `ecall` read); a print
    or exit `ecall` writes nothing, so nothing waits for it. The sample
    tests never read `a0` right after an `ecall`, so this is the one timing
    rule they do not confirm; it is the natural one.
33. **Statistics count committed instructions only.** Stalls, redirects,
    branches, jumps and forwards are added when an instruction commits, so
    instructions fetched behind the exit `ecall` count nothing and `cycles
    = retired + stalls + flushes + 4` (flushes = the penalty x redirects)
    holds exactly for every program that ends normally, in every
    configuration. `forwards` counts forwarded operands, `ecall`'s
    included, and matches every figure in the reference's goldens; lab
    sheet 4 prints a different `forwards` figure for `t1` (12 against our
    23) and does not require it to match. `squashed` counts what redirects
    throw away, not a fault's drain.
34. **Faults are precise, for any latencies.** A fault becomes visible only
    when the faulting instruction reaches WB; younger instructions are
    discarded and older long-latency ones finish first. Wrong-path
    instructions never fault. No instruction may finish EX before an older
    load or store that can still fault (a `precise` stall; it only happens
    with `--latency int=3` or more).
35. **Debugger breakpoints are precise too.** In the pipeline, `run` holds the
    instruction at a breakpoint in ID until everything older has committed,
    so the state shown is the single-cycle model's at that point. `step`
    counts clock cycles in the pipeline and instructions in the single-cycle
    model.
36. **Branch predictor tables have 64 entries**, indexed by pc bits [7:2],
    with no tag, as in lab sheet 4. 1-bit entries start not taken and 2-bit
    counters weakly not taken (the sheet's reference choice); `btfn`
    predicts taken only for `target < pc`; gshare keeps 6 bits of global
    history, updated when a branch resolves.
37. **Lab sheets 4 and 5's programs are reconstructions.** Only sheet 4's
    `t1` is printed; the others were rebuilt from the sheets' descriptions.
    Sheet 4's reproduce every figure in its tables. Sheet 5's were tuned
    to its table before the sample tests showed the reference's stall rule
    and `ecall` operands; under those they match the forwarding figures'
    cycles but not the stall figures (labs.md), because they are not the
    sheet's programs.
38. **Not modelled:** caches, virtual memory, traps and interrupts (a fault
    stops the machine), compressed and double-precision instructions, and
    self-modifying code (instructions already fetched are not fetched again
    after a store to them; `fence.i` is a no-op).

## Deliverables and where they are

| Topic | Files | Notes |
|-------|-------|-------|
| Simulator basics | `core/`, `isa/rv32i_base.c`, `assembler/`, `ui/` (the course's reference), `app/` (debugger, extras), `machine.c`, `main.c` | [01-simulator-basics.md](01-simulator-basics.md) |
| The evaluation | `core/sim_engine.h`, `machine.c`, `make submission`, `tests/evaluator/`, `tests/check_evaluator.py` | [labs.md](labs.md), `RUNNING.md` |
| Pipeline | `pipeline/pipeline_state.*`, `pipeline/pipeline_stages.c`, `pipeline/pipeline_diagram.c`, `machine.c` | [02-pipeline.md](02-pipeline.md), [labs.md](labs.md) |
| Hazard detection and forwarding | `pipeline/hazard_interface.h`, `hazard_common.c`, `hazard_naive.c`, `hazard_forwarding.c` | [03-hazards-forwarding.md](03-hazards-forwarding.md) |
| Branch predictor | `pipeline/branch_predictor_interface.h`, `branch_predictor*.c` | [04-branch-prediction.md](04-branch-prediction.md), [labs.md](labs.md) |
| FP operations unit | `isa/rv32f.c`, `isa/zicsr.c`, `core/csr.c`, `pipeline/functional_units.*` | [05-floating-point.md](05-floating-point.md) |
| RV32M | `isa/rv32m.c` | [01-simulator-basics.md](01-simulator-basics.md) |
| Tests | `tests/` | [testing.md](testing.md) |
