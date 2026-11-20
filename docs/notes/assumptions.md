# Decisions and assumptions

Most of the simulator's behaviour is fixed by the course: its base (the
Lab 5 skeleton) supplies the CPU state, memory, assembler, decoder, user
interface and the frame of the pipeline, and its reference simulator's
outputs are reproduced exactly (`evaluation.md`). This note collects what
is left: the one change made to the course's `main.c`, the behaviour the
course's material does not pin down and what the code does there, the
dependence of the F extension on the host's floating-point unit, the
properties inherited unchanged from the base that a user of the simulator
should know (many of them surprising), the differences from RARS that
matter when cross-checking, and why the earlier version of this project
was replaced. Each point gives the reason, and the examples were run on
`./rvsim`.

## 1. An option that is not understood is a warning

The course's `main.c` stopped with an error (exit code 1) on an unknown
option, or on an unknown name after `--hazard` or `--predictor`. Ours
prints a warning on standard error and goes on; an unknown hazard unit or
predictor name leaves the default in place:

```
$ ./rvsim prog.s --batch --hazard stal --predictor 2-bit '#' comment
warning: unknown hazard unit 'stal' ignored (available: none, stall, forward)
warning: unknown branch predictor '2-bit' ignored (available: not-taken, btfn, 1bit, 2bit)
warning: unrecognized option '#' ignored
warning: unrecognized option 'comment' ignored
...
pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
```

and the exit code is 0 (`prog.s` here is the five-instruction program of
section 4.1 that prints 42). Why: the evaluator passes the words of a test's
`# RUN:` line to `./rvsim`, and a run that exits with any code other than 0
scores 0% on registers and counters. `evaluate.py` drops a leading label
and `--batch`/`--trace`, but anything after the options (a comment written
on the same line, say) reaches the simulator; a hard error would throw the
whole test away, where a warning costs nothing. The price is that a typing
mistake in a name runs the default configuration instead of failing, which
the warning makes visible. This is the only change to `main.c`; `./rvsim`
with no arguments still prints the usage and exits with 1.

## 2. Behaviour the course's material leaves open

### 2.1 A taken branch whose target is pc + 4

The branch handlers (the course's `isa/rv32i_base.c`) report their outcome
only by setting `next_pc`; nothing tells EX whether the condition was true.
So `stage_ex()` judges a branch by the next pc alone:

```c
if (c->is_branch) {
    p->stats.branches++;
    if (next_pc != d->pred_next) p->stats.branch_mispredicts++;
    p->cfg.predictor->update(&p->bp, d->pc, d->pc + (uint32_t)d->instr.imm,
                             next_pc != d->pc + 4);
}
...
if (next_pc != d->pred_next) { o->redirect = 1; ... }
```

For a branch whose target is the next instruction, both possible next pcs
are pc + 4. Whatever IF predicted, it fetched pc + 4, so the branch is never
a mispredict and never a redirect; it is counted in `branches`. And the
predictor is updated with "not taken", even when the condition was true.

That last point is visible only through aliasing, when another branch uses
the same table entry (pc bits 7..2). In this program the `bne` at 0x0c and
the `beq` at 0x10c share entry 3, and the `beq` (always taken, target pc +
4) runs before each `bne`:

```asm
# bne at 0x0c and beq at 0x10c share predictor entry 3 (pc[7:2]).
# The beq is always taken, but its target is the next instruction.
main:
    addi t0, zero, 5
loop:
    jal  ra, probe
    addi t0, t0, -1
    bne  t0, zero, loop      # 0x0c: taken 4 times, then not taken
    addi a7, zero, 10
    ecall
    .align 256
probe:
    nop
    nop
    nop
    beq  zero, zero, after   # 0x10c: always taken, target = pc + 4
after:
    ret
```

| predictor | cycles | mispredicts | redirects |
|---|---|---|---|
| `not-taken` | 65 | 4 | 9 |
| `btfn` | 59 | 1 | 6 |
| `1bit` | 65 | 4 | 9 |
| `2bit` | 65 | 4 | 9 |

(43 instructions retire in each; `branches = 10`, `jalr = 5`.) With
`1bit` and `2bit` the `beq` updates entry 3 as "not taken" right before
every `bne`, so the entry never predicts taken when the `bne` looks it up,
and the `bne` misses all four of its taken executions. With a fourth
`nop` in `probe` (after the label: before `.align 256` it would change
nothing), the `beq` moves to 0x110 (entry 4), and `1bit` and `2bit` give
61 cycles and 2 mispredicts. Since IF fetches the same
address either way, "taken to pc + 4" and "not taken" are the same event
for the pipeline, and treating them alike is consistent.

### 2.2 What the forward unit does with a load in MEM

`forward_source()` in `pipeline/hazard_forward.c` looks for the newest
producer of a source register: the instruction in MEM, then the one in WB.
When the producer in MEM is a load it returns `FWD_NONE`:

```c
if (in->mem.valid && in->mem.ctrl.dst == src) {
    return in->mem.ctrl.mem_op == MEMOP_LOAD ? FWD_NONE : FWD_EX_MEM;
}
```

The EX/MEM latch of a load holds its address, not its value (the value
exists only at the end of MEM), so there is nothing correct to forward; and
falling through to an older value in MEM/WB would be wrong too, since the
load is the newer producer. But the case never arises: an instruction that
needs a load's result directly behind the load is in ID while the load is
in EX, and `decide_forward()` stalls it for exactly that (the load-use
stall). One cycle later the load is in WB and the value comes from MEM/WB.
The stall is dropped only in a cycle in which EX redirects or stops, and
then the instruction in ID is squashed anyway. So the `FWD_NONE` answer is
a safe value for an impossible input, not a behaviour that shows.

### 2.3 Other choices

* **`ecall` reads a7 and a0 as sources.** `control_from_instr()` gives
  `FMT_I_SYS` `src1 = a7` and `src2 = a0`, so the hazard units treat the
  system call like any instruction that reads two registers: it waits for
  them (stall unit) or gets them forwarded (forward unit), as
  `tests/programs/timing/ecall_operands.s` shows. Its handler runs in EX,
  so a number is printed when the `ecall` is in EX. That is safe because
  nothing that has executed in EX is later discarded by a fault, the exit
  or a wrong guess (`05-m-and-f-extensions.md`, section 4.4): only a run cut
  short by `--max-cycles` can print for an `ecall` that never retires.
* **A `jalr` to pc + 4** is counted in `jalr` but is not a redirect,
  because IF fetched the right instruction
  (`tests/programs/timing/jalr_to_next.s`).
* **A stall requested in a cycle that redirects or stops** is not counted:
  the instruction it would hold is being squashed
  (`tests/programs/timing/stall_in_redirect_cycle.s`).
* **fcsr is read and written in EX**, in program order, with no hazard
  logic (`05-m-and-f-extensions.md`, section 4.4).
* **The final pc.** After an exit or a fault both models leave pc at the
  instruction that exited or faulted. When `--max-cycles` stops a run, the
  single-cycle model's pc is the next instruction to execute, and the
  pipeline's is the next address IF would fetch; the pipeline is then
  mid-flight, and fcsr may already hold the flags of an instruction that
  has not written back.

## 3. The F extension depends on the host

The F results and flags are computed by the host's floating-point unit and
C library (`fesetround`, `fetestexcept`, `sqrtf`, `fmaf`, `nearbyint`...)
and corrected by hand where RISC-V's rules differ (`05-m-and-f-extensions.md`,
section 2). That relies on properties of the host:

* `float` arithmetic is done in single precision, so each operation rounds
  once. On x86-64 `FLT_EVAL_METHOD` is 0 (SSE). A host that evaluated in
  wider precision would round twice.
* Underflow is detected after rounding, as RISC-V requires. x86-64 does
  that: `tests/programs/fp/underflow_tininess.s` (a product just below
  2^-126 that rounds up to 2^-126 raises NX but not UF) passes, and so do
  the underflow-threshold vectors of `check_fp.py`. IEEE 754 also allows
  detection before rounding; a host that did that would raise UF in a few
  extra cases.
* The C library's `fmaf` and `sqrtf` are correctly rounded in every mode.
* The host's own NaN (0xffc00000 on x86-64) and its missing NV for
  inf x 0 + qNaN are overridden in the code, so they do not leak.

`tests/check_fp.py` measures all of this, but only on the machine where it
runs: 1,140,000 results with 0 wrong on the x86-64 Linux host where these
notes were produced. On another machine, run it there before trusting the
F extension. The course's evaluator asks for Linux (or WSL) with `gcc` and
`make`; it does not name a processor.

## 4. Inherited from the course's base, unchanged

These come from the course's `core/`, `assembler/` and `isa/rv32i_base.c`,
which are kept byte for byte (the reference simulator behaves the same way,
and its outputs are reproduced exactly). Several are surprising, and test
programs must respect them.

### 4.1 The machine

* **All registers start at 0, `sp` included** (`cpu_reset()`). A program
  that pushes without setting `sp` writes below address 0:

  ```asm
  main:
      addi sp, sp, -4      # sp starts at 0: this gives 0xfffffffc
      sw   ra, 0(sp)
      addi a7, zero, 10
      ecall
  ```

  ends with `status = MEM_FAULT` and `sw out of bounds at address
  0xfffffffc`. Set it first, for example `lui sp, 0x10` (0x10000).
* **Memory is one flat block of 1 MB** (`--mem-size` changes it), from
  address 0. There is no separate text, data or stack segment; any access
  at or past the end is a `MEM_FAULT`. Accesses may be misaligned: memory
  is read and written byte by byte.
* **Two system calls.** `ecall` with a7 = 1 prints a0 as a signed decimal
  integer (no separator, no newline), with a7 = 10 it exits. Any other a7
  prints `[warning] unhandled ecall a7=... (ignored)` on standard error and
  execution continues. With `--hazard none` the `ecall` may read a stale
  a7. This program prints 42 and exits under every hazard unit except
  `none`:

  ```asm
  main:
      addi a0, zero, 42
      addi a7, zero, 1
      ecall                # print a0
      addi a7, zero, 10
      ecall                # exit
  ```

  With `--hazard none` the first `ecall` reads a7 = 0 (the warning
  `unhandled ecall a7=0 at pc=0x00000008`), the second reads the 1 written
  by the first `addi a7` and prints 42, the exit is never seen, and the
  run ends in `ILLEGAL_INSTRUCTION` at 0x14, the zero word after the code.
* **The single-cycle model counts a faulting instruction's cycle only if
  the fault comes from its handler.** `execute_cycle()` counts the cycle
  after the handler has run, so a load outside memory or an illegal
  rounding mode is counted, but a fetch outside memory or an undecodable
  word returns before the count: `tests/programs/faults/load_out_of_range.s`
  ends at 5 cycles with 4 instructions completed,
  `tests/programs/faults/illegal_word.s` at 2 cycles with 2 completed.
* **`--max-cycles`** (default 1,000,000) stops a run with
  `status = RUNNING` and `-> stopped: reached max cycle limit (N)`.

### 4.2 The assembler

* **Code and data share one address space, in source order.** `.text` and
  `.data` change nothing; a label is the address where it stands. The
  program starts at the label `main`, or at address 0 if there is none.
* **Few pseudo-instructions:** `li` and `la` (both always `lui` + `addi`,
  8 bytes, even for a small constant), `mv`, `nop`, `ret`, `j`, and the FP
  and CSR aliases (`fmv.s`, `fneg.s`, `fabs.s`, `frcsr`, `fscsr`, `frrm`,
  `fsrm`, `frflags`, `fsflags`, `fsrmi`, `fsflagsi`, `csrr`, `csrw`,
  `csrs`, `csrc`, `csrwi`, `csrsi`, `csrci`). There is no `beqz`, `bnez`,
  `bgt`, `ble`, `call`, `not`, `neg`, `.string` or `.space`. `li` accepts a
  label (`li t0, buf` loads its address).
* **No range checks on immediates.** A value is cut to the bits of its
  field without a word: `addi t1, zero, 2048` gives 0xfffff800 (-2048) and
  `addi t2, zero, 4096` gives 0.
* **Numbers are read with `strtol(..., 0)`**: `0x` is hex, and a leading
  `0` means octal, so `addi t0, zero, 010` gives 8.
* **`.align N` pads to a multiple of N bytes** (most assemblers take N as a
  power of two). In data that starts at 0 with `.byte 1`, a following
  `.align 2` moves to address 2; after one more byte, `.align 4` moves to
  4. `tests/programs/assembler/align_bytes.s` checks more.
* **Code after odd-sized data is not aligned.** Nothing aligns an
  instruction. A program whose first line of data is `.byte 1` starts
  `main` at address 1, and it runs (fetches are byte by byte), until a
  `jalr`: `jalr` clears bit 0 of its target, so a `ret` to the odd return
  address lands one byte early. With `.byte 1` and then `main: jal ra, f`,
  `addi a7, zero, 10`, `ecall`, `f: ret`, the `ret` goes to 0x4 instead of
  0x5, and the run ends in `ILLEGAL_INSTRUCTION` at `pc = 0x00000004` in
  both models. Put `.align 4` before code that follows data.
* **Limits.** At most 8192 source lines (more is an error). A line is read
  in pieces of at most 511 characters, so a longer line, even one with a
  long comment, continues as a new line, which usually does not assemble.
  At most 255 characters of operands per line; the rest is cut off without
  a word: on a `.word` line with 286 characters of operands, the 22nd
  value, `0x77777777`, is cut to `0x7` and stored as 7, and the 23rd and
  24th are lost. At most 64 values per data line; the rest are dropped
  without a word (70 values on one `.word` line store 64). A label keeps
  at most 63 characters: a longer one is cut when it is defined, so a
  reference to it by its full name is an `undefined symbol`.

### 4.3 The decoder

* **Fused multiply-add with any format bits.** The four fused instructions
  are registered with funct7 = -1, so bits 26..25 (the format: 00 single,
  01 double, ...) are not checked. The word 0x121001c3, an `fmadd` with
  format 01, runs as `fmadd.s ft3, ft0, ft1, ft2` (2.0 x 3.0 + 4.0 gave
  0x41200000).
* **`ecall` with any immediate.** `ecall` is matched on its opcode and
  funct3 only (funct7 = -1, and its rs2 field is not fixed), so
  0x00100073 (`ebreak`), which differs from `ecall` only in bit 20, runs
  as an `ecall`.

This matters when a program without hazard handling runs into its data
and executes data words as instructions: the course's decoder accepts these
words, and since this simulator uses that decoder unchanged, it does what
the reference does with them.

## 5. Differences from RARS that matter when cross-checking

RARS 1.6 is the simulator of the course's labs and the independent check
of `tests/check_rars.py`. Where it differs:

* **Memory layout.** RARS puts code at 0x00400000 and data at 0x10010000,
  and starts with `sp = 0x7fffeffc` and `gp = 0x10008000` (read from RARS
  for a program that sets neither). Here everything starts at address 0
  and every register at 0. Any register that holds an address differs:
  `la t1, v` for the first data word gives 0x10010000 in RARS and 0 here.
* **`li rd, label`** is rejected by RARS ("operand is of incorrect type");
  use `la`, which both accept.
* **Assembler details** recorded in the headers of the programs that RARS
  skips: RARS aligns `.align n` to 2^n bytes, has no `//` comments, writes
  `csrw`/`csrs`/`csrc` with the register first, lacks `fsrmi` and
  `fsflagsi`, traps on misaligned accesses, does not let a program read its
  own code, and reports a fault as a runtime exception rather than a
  status. It has many more system calls; here a7 = 4, say, is ignored
  with a warning.
* **Floating point.** RARS 1.6 departs from the F specification in places,
  so where they disagree the specification decides. Lab sheet 5 lists four
  (arithmetic on a signalling NaN returns the NaN unchanged without NV; no
  NV for `fmadd.s(inf, 0, qNaN)`; `fcvt.w.s` of 2.5 under rne gives 3; NV
  and NX together for `fcvt.wu.s` of -2.5), and the headers of
  `tests/programs/fp/` record more: tininess detected before rounding
  (`underflow_tininess.s`), `flt.s`/`fle.s` wrong with an infinite operand
  (`compare_inf.s`, where `flt.s(-inf, inf)` gives 0), NV with NX for
  invalid conversions (`fcvt_invalid_flags.s`), and in `fused_special.s`
  no flag for inf x 0 + qNaN and +0 instead of -0 for an exact zero sum
  under rdn.

## 6. The earlier version, and why it was replaced

The project was first built on an extended base of its own (kept in git
as the tag `own-base-v1`). It was rebuilt on the course's updated base.
One reason is the build: the Lab 5 reference `ui/`, which the evaluator
swaps in, uses `cpu_frm()` and the `FFLAG_*` names of the course's
`core/cpu_state.h`, and the earlier version's `core/` had neither. The
other is behaviour.

Before the switch the two versions were run side by side on about 4,000
random programs and on the old test suite. With the stall or the forward
unit they agree on every register and every counter in every run. They
differ only where the earlier version departed from the course's code:

* it had a stack segment at the top of the address space (the course's
  memory is one flat 1 MB block, and `sp` starts at 0);
* it implemented RARS-style system calls (the course's `ecall` knows only
  print-integer and exit and ignores the rest, which matters under
  `--hazard none`, where a7 can be stale);
* it aligned code after odd-sized data (the course's assembler does not);
* it rejected some words that the course's decoder accepts as instructions
  (for example fused multiply-add encodings whose format bits are not 00),
  which matters when a program without hazard handling runs into its data;
* it stopped slightly differently at the cycle limit;
* in the single-cycle model it did not count the cycle of an instruction
  that faults inside its handler;
* it counted fewer stalls in a run that ends in a fault.

In each of these corners the earlier version followed its own design,
while the expected outputs of the hidden tests come from the course's
reference simulator, which follows the course's code. Hence the move: on
the course's base, the behaviour in all of them comes from the course's
own code.
