# 01. Simulator basics: the machine and the given code

The simulator reads a RISC-V assembly file, assembles it into a flat
memory image, and runs it on one of two machines: the single-cycle
executor (`--single-cycle`) or the 5-stage pipeline (the default, note
02). Both machines share everything described here: one instruction table
used by both the assembler and the decoder, a CPU state that holds the x
and f registers as raw 32-bit patterns plus `fcsr`, one zero-filled block
of memory starting at address 0, and instruction handlers that each
execute one whole instruction on a `CPUState`. Apart from the M, F and
Zicsr handlers, all of this is the course's Lab 5 skeleton as handed out;
knowing it well matters because the pipeline reuses these pieces instead
of re-implementing them.

## Where the code is

| File | What it holds | Written by |
|---|---|---|
| `main.c` | options, start-up, choice of machine | course (one change, section 10) |
| `core/isa_registry.h`, `core/isa_registry.c` | the instruction table | course |
| `core/cpu_state.h`, `core/cpu_state.c` | registers, `fcsr`, status | course |
| `core/memory.h`, `core/memory.c` | the memory block | course |
| `core/decoder.c` | `decode_instruction()` | course |
| `core/executor.c` | `execute_cycle()`: the single-cycle machine | course |
| `core/sim_engine.h`, `core/sim_engine.c` | `SimEngine`: what the UI drives | course |
| `isa/rv32i_base.c` | the RV32I handlers and `ecall` | course |
| `isa/rv32m.c`, `isa/rv32f.c`, `isa/zicsr.c` | M, F and CSR handlers | ours (the registration calls were given) |
| `assembler/assembler.c` | the two-pass assembler | course |
| `ui/cli_display.c` | register dump, `--trace`, the debugger | course (the evaluator's reference `ui/`) |

## 1. One run, start to finish

`main()` in `main.c` does this, in this order:

1. Parse the options (section 10).
2. Fill the instruction table: `isa_registry_init()`, then
   `register_rv32i_base()`, `register_rv32m()`, `register_rv32f()`,
   `register_zicsr()`. This must come first, because the assembler finds
   every mnemonic in that table.
3. `memory_init(&mem, mem_size)`: one zeroed block, 1 MB by default.
4. `assemble_file(program_path, &mem, &entry_point, &err)`: code and data
   go straight into memory from address 0; the entry point is the label
   `main`. An assembly error ends the program with exit code 1.
5. `cpu_reset(&cpu, entry_point)`: every register 0, `pc = entry_point`.
6. Build a `SimEngine`: `sim_engine_single_cycle()` or, for the pipeline,
   `pipeline_reset()` and `pipeline_make_engine()`.
7. `run_batch()` with `--batch`, otherwise the debugger `run_repl()`.

## 2. The instruction registry

Every instruction is one entry in a table (`core/isa_registry.h`):

```c
typedef void (*ExecuteFn)(CPUState *cpu, Memory *mem, DecodedInstr *instr);

typedef struct {
    const char *mnemonic;
    uint32_t    opcode;
    int32_t     funct3;   /* -1 means "don't care / not part of this encoding" */
    int32_t     funct7;   /* -1 means "don't care / not part of this encoding" */
    InstrFormat format;
    ExecuteFn   execute;
} InstructionHandler;
```

The same table serves both directions. The assembler looks an entry up by
mnemonic (`isa_find_by_mnemonic()`) and encodes the operands with the
entry's opcode, funct3, funct7 and format; the decoder looks it up by bit
pattern (`isa_find_by_opcode()`) and calls its `execute` function. So the
assembler can never encode an instruction the decoder does not know, and
adding an instruction is one `register_instruction()` call: nothing in
`core/` changes. Both lookups are linear scans:

* `isa_find_by_opcode(opcode, funct3, funct7, rs2)` returns the FIRST
  entry whose opcode matches and whose funct3 and funct7 match or are -1
  (and, for entries flagged `IF_RS2_FIXED`, whose rs2 selector matches).
* `isa_find_by_mnemonic()` returns the LAST entry with that name, so a
  later registration would win for the assembler.

The format tells the assembler what operands to expect and tells the
decoder how to rebuild the immediate:

| Format | Operands | Example | Immediate rebuilt by the decoder |
|---|---|---|---|
| `FMT_R` | `rd, rs1, rs2` | `add a0, a1, a2` | none |
| `FMT_I` | `rd, rs1, imm` | `addi a0, a1, 4` | bits 31:20, sign-extended |
| `FMT_I_LOAD` | `rd, imm(rs1)` | `lw a0, 0(sp)` | bits 31:20, sign-extended |
| `FMT_I_JALR` | `rd, imm(rs1)` | `jalr ra, 0(t0)` | bits 31:20, sign-extended |
| `FMT_I_SHAMT` | `rd, rs1, shamt` | `slli a0, a1, 3` | bits 24:20 (funct7 is part of the opcode) |
| `FMT_I_SYS` | none | `ecall` | none |
| `FMT_S` | `rs2, imm(rs1)` | `sw a0, 0(sp)` | bits 31:25 and 11:7, sign-extended |
| `FMT_B` | `rs1, rs2, label` | `beq a0, a1, foo` | 13-bit even offset, sign-extended |
| `FMT_U` | `rd, imm` | `lui a0, 0x10000` | bits 31:12, low 12 bits zero |
| `FMT_J` | `rd, label` | `jal ra, foo` | 21-bit even offset, sign-extended |
| `FMT_R2` | `rd, rs1[, rm]` | `fsqrt.s fa0, fa1` | none (the rs2 field is part of the opcode) |
| `FMT_R4` | `rd, rs1, rs2, rs3[, rm]` | `fmadd.s fa0, fa1, fa2, fa3` | none (rs3 is bits 31:27) |
| `FMT_CSR` | `rd, csr, rs1` | `csrrw t0, fcsr, t1` | the CSR number, bits 31:20, unsigned |
| `FMT_CSRI` | `rd, csr, uimm5` | `csrrwi t0, frm, 2` | the CSR number; the rs1 field holds the 5-bit immediate |

### The Lab 5 flags

Lab 5 added per-instruction flags, given with `register_instruction_ex()`:

| Flag | Meaning |
|---|---|
| `IF_RD_FP` | `rd` names an f register (otherwise an x register) |
| `IF_RS1_FP`, `IF_RS2_FP`, `IF_RS3_FP` | the same for `rs1`, `rs2`, `rs3` |
| `IF_HAS_RM` | funct3 is a rounding mode: registered with funct3 = -1; the assembler accepts an optional `, rm` operand and encodes `dyn` (7) without one |
| `IF_RS2_FIXED` | the rs2 field is part of the opcode and must equal the registered selector (this is how `fcvt.w.s`, rs2 = 0, and `fcvt.wu.s`, rs2 = 1, are told apart) |

The flags are kept in arrays parallel to the table (`g_flags`,
`g_rs2_sel` in `core/isa_registry.c`), not in `InstructionHandler`, so
every older six-field registration still compiles unchanged;
`isa_flags(h)` finds an entry's index by pointer difference. Three places
read them: the assembler (which register names each operand accepts,
whether `, rm` is allowed, what goes in a fixed rs2 field), the decoder
(`IF_RS2_FIXED`) and the pipeline's `control_from_instr()` (which
register file each operand lives in, note 03). The handlers do not: each
one calls `cpu_read_reg()` or `cpu_read_freg()` itself.

In all, 80 entries are registered: 38 RV32I, 8 M, 6 Zicsr and 28 F. The
28 F entries are 26 instructions plus `fmv.x.s` and `fmv.s.x`, older
spellings of `fmv.x.w` and `fmv.w.x`, registered after them so that the
decoder (first match) finds the official names.

## 3. CPUState

```c
typedef struct {
    uint32_t regs[NUM_REGS];    /* x0..x31. x0 is always read as 0 (enforced in accessors) */
    uint32_t fregs[NUM_REGS];   /* f0..f31: raw IEEE 754 single-precision bit patterns (f0 is a real register) */
    uint32_t fcsr;              /* frm + fflags, see above */
    uint32_t pc;
    uint32_t next_pc;           /* instruction handlers write here; executor commits it to pc */
    CPUStatus status;
    uint64_t cycle_count;

    /* Diagnostics for the CLI when something goes wrong */
    uint32_t fault_addr;
    char fault_msg[128];
} CPUState;
```

* **x registers.** Every access goes through `cpu_read_reg()` (index 0
  reads 0) and `cpu_write_reg()` (a write to index 0 is dropped). The x0
  rule lives in exactly one place, so no handler can forget it.
* **f registers** hold raw bit patterns (`uint32_t`), never a C `float`.
  A value becomes a `float` only for the length of an arithmetic
  operation, so loads, stores, moves and sign injections keep NaN
  payloads and signalling NaNs exactly. `f0` is an ordinary register.
* **`fcsr`**: bits 7:5 are `frm` (the dynamic rounding mode), bits 4:0
  `fflags`, the accrued exception flags NV, DZ, OF, UF, NX (0x10, 0x08,
  0x04, 0x02, 0x01). `cpu_raise_fflags()` ORs flags in; only the CSR
  instructions clear them. `fflags`, `frm` and `fcsr` (CSR numbers 1, 2,
  3) are the only CSRs.
* **`pc` and `next_pc`.** The executor sets `next_pc = pc + 4` before a
  handler runs; a taken branch or a jump overwrites `next_pc`; the
  executor then copies it into `pc`.
* **`status`** is how errors travel, since C has no exceptions:
  `CPU_RUNNING`, `CPU_ILLEGAL_INSTRUCTION`, `CPU_MEM_FAULT`,
  `CPU_ECALL_EXIT` (and `CPU_HALTED`, which nothing in this code ever
  sets). A handler that fails sets `status`, `fault_addr` and a message in
  `fault_msg`; the UI prints them. Nothing in `core/` or `isa/` calls
  `exit()`.
* **`cycle_count`** is the `cycles` the dump prints.

`cpu_reset()` zeroes every x and f register (`sp` included), `fcsr` and
the cycle count, and sets `pc` and `next_pc` to the entry point. A program
that uses a stack must set `sp` itself.

## 4. Memory

```c
typedef struct {
    uint8_t *data;
    uint32_t size;
} Memory;
```

* **One flat block** of `size` bytes from address 0 (`calloc`, so it
  starts as zeros). The default is `1u << 20` = 1 MB (addresses 0 to
  0xFFFFF); `--mem-size N` changes it. There are no segments: no separate
  text, data or stack area and no memory-mapped devices. Code, data and
  any stack the program sets up share the block.
* **Little-endian**, assembled byte by byte rather than by casting the
  byte array to `uint32_t *`, which avoids alignment and aliasing
  undefined behaviour in C:

  ```c
  MemStatus memory_read_word(const Memory *mem, uint32_t addr, uint32_t *out) {
      if ((uint64_t)addr + 3 >= mem->size) return MEM_ERR_OUT_OF_BOUNDS;
      *out = (uint32_t)mem->data[addr]
           | ((uint32_t)mem->data[addr + 1] << 8)
           | ((uint32_t)mem->data[addr + 2] << 16)
           | ((uint32_t)mem->data[addr + 3] << 24);
      return MEM_OK;
  }
  ```

* **Bounds-checked**: every byte of the access must be inside the block,
  otherwise `MEM_ERR_OUT_OF_BOUNDS` (the caller turns that into
  `CPU_MEM_FAULT`). The `uint64_t` cast keeps `addr + 3` from wrapping
  around near 0xFFFFFFFF. The last usable word is at 0xFFFFC;
  `tests/programs/faults/store_out_of_range.s` stores there and then at
  0x100000, which faults.
* **No alignment requirement**: a halfword or word may start at any
  address (`tests/programs/memory/misaligned.s`).

## 5. The decoder

`decode_instruction(raw, &out, &handler)` in `core/decoder.c`:

1. Cuts the fields that sit at fixed positions in every format: opcode
   (6:0), rd (11:7), funct3 (14:12), rs1 (19:15), rs2 (24:20), funct7
   (31:25) and rs3 (31:27).
2. Looks up `(opcode, funct3, funct7, rs2)` in the registry. No match:
   `DECODE_UNKNOWN_INSTRUCTION` and a NULL handler.
3. Rebuilds the immediate according to the format of the entry it found
   (table in section 2).

It fills a `DecodedInstr`:

```c
typedef struct {
    uint32_t opcode;
    uint32_t funct3;
    uint32_t funct7;
    uint32_t rd, rs1, rs2;
    uint32_t rs3;     /* bits 31:27, FMT_R4 only */
    int32_t  imm;     /* for FMT_CSR/FMT_CSRI: the 12-bit CSR number */
    uint32_t raw;
} DecodedInstr;
```

The word 0x00000000 has opcode 0, which no entry uses, so zero-filled
memory is not code. A program without an exit runs into it and stops with
`ILLEGAL_INSTRUCTION` (`tests/programs/faults/falls_off_end.s`).

## 6. The single-cycle executor

`execute_cycle()` in `core/executor.c` is the whole single-cycle machine:
fetch, decode, run the handler, commit `next_pc`.

```c
    DecodedInstr instr;
    const InstructionHandler *handler;
    if (decode_instruction(raw, &instr, &handler) != DECODE_OK) {
        cpu->status = CPU_ILLEGAL_INSTRUCTION;
        cpu->fault_addr = cpu->pc;
        snprintf(cpu->fault_msg, sizeof(cpu->fault_msg),
                 "unknown instruction 0x%08x at pc=0x%08x (no handler registered)",
                 raw, cpu->pc);
        return cpu->status;
    }

    /* Default: fall through to the next instruction. Branch/jump handlers
     * overwrite cpu->next_pc themselves when they're taken. */
    cpu->next_pc = cpu->pc + 4;

    handler->execute(cpu, mem, &instr);

    if (cpu->status == CPU_RUNNING) {
        cpu->pc = cpu->next_pc;
    }
    cpu->cycle_count++;
```

Before this excerpt, a fetch outside memory sets `CPU_MEM_FAULT` and
returns. So exactly when a cycle is counted:

| What happens in the call | Cycle counted? | `pc` afterwards |
|---|---|---|
| the fetch is outside memory | no (returns before `cycle_count++`) | the address that could not be fetched |
| no handler matches the word | no (returns before `cycle_count++`) | that instruction |
| the handler faults (load or store outside memory, unknown CSR, invalid rounding mode) | yes | that instruction (not advanced) |
| the handler is the exit `ecall` | yes | the `ecall` (not advanced) |
| anything else | yes | `next_pc` |

So with `--single-cycle`, `cycles` is the number of instructions whose
handler was called, the exit `ecall` and a faulting load or store
included. Measured on the fault tests:

| Program (`tests/programs/faults/`) | What it does | `cycles` |
|---|---|---|
| `illegal_word.s` | `li s0, 5` (2 instructions), then the word 0xffffffff | 2 |
| `load_out_of_range.s` | 4 instructions (two `li`), then a `lw` outside memory | 5 |
| `fetch_out_of_range.s` | 5 instructions, the last a `jalr` to 0x00100000 | 5 |

The single-cycle machine is the correctness reference for the pipeline:
with a hazard unit, the pipeline must end every test program with the
same registers, `fcsr` and `pc` (`tests/run_tests.py` checks this).

## 7. What a handler looks like

All handlers have the `ExecuteFn` signature and do the whole instruction
on the `CPUState` they are given. From `isa/rv32i_base.c`:

```c
static void exec_add(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    cpu_write_reg(c, i->rd, cpu_read_reg(c, i->rs1) + cpu_read_reg(c, i->rs2));
}
```

```c
static void exec_beq(CPUState *c, Memory *m, DecodedInstr *i) { (void)m;
    if (cpu_read_reg(c, i->rs1) == cpu_read_reg(c, i->rs2)) c->next_pc = c->pc + (uint32_t)i->imm;
}
```

```c
static void exec_lw(CPUState *c, Memory *m, DecodedInstr *i) {
    uint32_t addr = cpu_read_reg(c, i->rs1) + (uint32_t)i->imm;
    uint32_t v;
    if (memory_read_word(m, addr, &v) != MEM_OK) { mem_fault(c, addr, "lw"); return; }
    cpu_write_reg(c, i->rd, v);
}
```

The pattern: read the sources through the accessors, compute, write the
destination; a branch writes `next_pc` only when it is taken, a jump
always does; a failure sets `status`, `fault_addr` and `fault_msg`
(`mem_fault()` does that) and returns without writing anything.

Our handlers follow the same pattern:

* `isa/rv32m.c`: the 8 M instructions, all `FMT_R` with funct7 = 1.
  Division never traps: divide by zero gives -1 (`div`), 2^32 - 1
  (`divu`) or the dividend (`rem`, `remu`), and `INT32_MIN / -1` gives
  `INT32_MIN` with remainder 0, special-cased before the C division
  (which would be undefined behaviour there).
* `isa/rv32f.c`: the 26 F instructions. Arithmetic runs on the host FPU
  with the rounding mode set through `<fenv.h>`, and the host's exception
  flags become `fflags`. A reserved rounding mode makes the instruction
  illegal.
* `isa/zicsr.c`: the 6 CSR instructions on `fflags`, `frm` and `fcsr`;
  any other CSR number makes the instruction illegal.

Because a handler does the whole instruction at once, the pipeline cannot
call it the way `execute_cycle()` does. Note 02 explains how it reuses
these same functions in EX (`run_handler()`), and why loads and stores
bypass them there.

## 8. System calls

```c
static void exec_ecall(CPUState *c, Memory *m, DecodedInstr *i) { (void)m; (void)i;
    uint32_t which = cpu_read_reg(c, 17); /* a7 */
    switch (which) {
        case 1:
            printf("%d", (int32_t)cpu_read_reg(c, 10)); /* a0 */
            fflush(stdout);
            break;
        case 10:
            c->status = CPU_ECALL_EXIT;
            break;
        default:
            fprintf(stderr, "[warning] unhandled ecall a7=%u at pc=0x%08x (ignored)\n", which, c->pc);
            break;
    }
}
```

* `a7 = 1`: print `a0` as a signed decimal, with no newline, so several
  prints run together: `tests/reference/lab1_skeleton/s3_control.s`
  prints 7, 55 and 120, which appear as `755120`.
* `a7 = 10`: exit. The status becomes `CPU_ECALL_EXIT`.
* Any other value: a warning on stderr; the program goes on.

There are no other services (no input, no strings). Note that `ecall`
reads two registers, `a7` and `a0`; in the pipeline that makes it a
consumer like any other instruction (note 03).

## 9. The assembler, in brief

`assemble_file()` in `assembler/assembler.c` (the course's code) makes two
passes over the source:

* **Pass 1** gives every label its address. It only needs sizes: 4 bytes
  per instruction or alias, 8 for `li` and `la`, the element size times
  the number of values for a data directive, the padding for `.align`.
* **Pass 2** encodes each line with `encode_instruction()` (the decoder
  in reverse) and writes it into memory; labels are now all known, so
  forward references work.

What it does:

* **One address space, in source order, from address 0.** `.text`,
  `.data` and `.globl` change nothing: whatever comes first in the file
  is at address 0. `tests/evaluator/sample.s` puts its data first, so its
  array is at 0 and `main` at 0x20.
* **`main` is the entry point** (0 if there is no `main`).
* **Directives**: `.word`, `.half`, `.byte`, `.float` (an IEEE single,
  rounded by `strtof`), `.align N` (pad with zeros to a multiple of N
  BYTES, not 2^N: `tests/programs/assembler/align_bytes.s`), `.text`,
  `.data`, `.globl`, `.global`. Data values may be labels.
* **Syntax**: comments start with `#` or `//`; mnemonics are not case
  sensitive; registers are `x0`-`x31`, the ABI names, `fp` (= `s0`),
  `f0`-`f31` and the FP ABI names; a label may share its line with an
  instruction; a label as a branch or jump operand is turned into a
  pc-relative offset, while a number there is taken as the offset itself.
* **`li` and `la` are always two instructions**, `lui rd, upper` then
  `addi rd, rd, lower`, even when the value would fit one `addi`. Pass 1
  must know the size of every line before any value is known (`li t0,
  label` may name a label defined later), so the size is fixed at 8. The
  split adds 0x800 before shifting:

  ```c
  static void li_split(int32_t value, uint32_t *upper20, int32_t *lower12) {
      int64_t v = value;
      int64_t upper = (v + 0x800) >> 12;
      int32_t lower = (int32_t)(v - (upper << 12));
      *upper20 = (uint32_t)(upper & 0xFFFFF);
      *lower12 = lower;
  }
  ```

  `addi` sign-extends its 12-bit immediate, so the low part must lie in
  -2048..2047. When bit 11 of the value is set, the low 12 bits read as a
  negative number, and the upper part has to be one larger to make up
  for it; adding 0x800 (half of 4096) before the shift rounds the upper
  part to the nearest multiple of 4096 instead of truncating, which does
  exactly that. Example from `tests/programs/assembler/alias_words.s`:
  `li t0, 0x800` is `lui t0, 1` then `addi t0, t0, -2048`
  (0x1000 - 2048 = 0x800).
* **Pseudo-instructions**: `li`, `la` (two words each), `mv rd, rs`
  (`addi rd, rs, 0`), `nop` (`addi x0, x0, 0`), `ret` (`jalr x0,
  0(ra)`), `j label` (`jal x0, label`).
* **Aliases** (one real instruction with rewritten operands): `fmv.s`,
  `fneg.s`, `fabs.s` (the three sign injections with both sources
  equal), `frcsr`, `fscsr`, `frrm`, `fsrm`, `frflags`, `fsflags`,
  `fsrmi`, `fsflagsi`, `csrr`, `csrw`, `csrs`, `csrc`, `csrwi`, `csrsi`,
  `csrci`. `tests/programs/assembler/alias_words.s` checks every
  pseudo-instruction and alias against the real encoding.
* **FP extras**: an optional rounding-mode operand (`rne`, `rtz`, `rdn`,
  `rup`, `rmm`, `dyn`; `dyn` when omitted); CSRs by name (`fflags`,
  `frm`, `fcsr`) or number.

What it does not have, or does not check:

* No `beqz`, `bnez`, `bgt`, `ble`, `call`, `tail`, `not`, `neg`, no
  `.string`, `.asciz` or `.space`.
* **No range checks.** An immediate is masked into its field without a
  message: `addi t0, x0, 5000` silently becomes `addi t0, x0, 904`
  (5000 & 0xFFF = 0x388), and a branch to a label out of reach wraps.
* **No automatic alignment.** After an odd number of data bytes, the next
  instruction or word starts at an odd address unless the program writes
  `.align 4` (`tests/programs/assembler/labels.s` pads by hand).
* **Silent limits per line**: operand text is cut after 255 characters
  (a value cut in the middle changes) and a data directive keeps at most
  64 values; the rest of the line is dropped without a message. Long
  tables are split over several lines, as
  `tests/programs/timing/predictor_aliasing.s` does.

## 10. SimEngine and main.c

The UI never calls the machines directly. It drives a `SimEngine`
(`core/sim_engine.h`):

```c
typedef struct SimEngine {
    const char *name;      /* shown in banners, e.g. "5-stage pipeline" */
    CPUState   *cpu;
    Memory     *mem;
    void       *ctx;       /* engine-private state (e.g. PipelineState*) */

    /* Advance the machine by exactly one clock cycle. */
    CPUStatus (*step)(struct SimEngine *e);

    /* Fill `out` with what each stage will work on in the NEXT cycle.
     * Returns the number of entries written (<= max). */
    int (*stage_views)(const struct SimEngine *e, PipelineStageView *out, int max);

    /* Optional (may be NULL): human-readable statistics, one item per
     * line, written into buf. Used by --batch and the REPL "stats" command. */
    void (*format_stats)(const struct SimEngine *e, char *buf, size_t buf_size);
} SimEngine;
```

* `sim_engine_single_cycle()` (`core/sim_engine.c`): `step` is
  `execute_cycle()`, `stage_views` reports one entry, `EXEC`, and
  `format_stats` is NULL, so no statistics are printed.
* `pipeline_make_engine()` (`pipeline/pipeline.c`): `step` is
  `pipeline_step()`, `stage_views` reports IF, ID, EX, MEM and WB, and
  `format_stats` prints the statistics block (note 02).

The options, read by `main()`:

| Option | Effect | Default |
|---|---|---|
| `--batch` | run to the end, then print the final state | debugger |
| `--trace` | with `--batch`: one line per cycle; ignored without `--batch` | off |
| `--single-cycle` | the single-cycle machine | pipeline |
| `--hazard none\|stall\|forward` | the hazard unit (note 03) | `forward` |
| `--predictor not-taken\|btfn\|1bit\|2bit` | the branch predictor (note 04) | `2bit` |
| `--max-cycles N` | stop after N cycles (`--batch` only) | 1000000 |
| `--mem-size N` | memory size in bytes | 1048576 |

Our one change to `main.c`: an option that is not understood, or an
unknown hazard unit or predictor name, is a warning on stderr and is
ignored, instead of ending the program (the course's version printed the
usage and exited with an error):

```
$ ./rvsim tests/programs/timing/straight_line.s --batch --foo --hazard bogus
warning: unrecognized option '--foo' ignored
warning: unknown hazard unit 'bogus' ignored (available: none, stall, forward)
assembled 'tests/programs/timing/straight_line.s' ok. entry point = 0x00000000
...
```

The run then goes on with the defaults (here the `forward` unit). The
reason: a stray word on a command line built by a script should not cost
a whole run.

## 11. The `--batch` dump

`run_batch()` (`ui/cli_display.c`) steps the engine until the status is no
longer `CPU_RUNNING` or `cycles` reaches `--max-cycles`, then prints the
state. For the evaluator's sample:

```
$ ./rvsim tests/evaluator/sample.s --batch
assembled 'tests/evaluator/sample.s' ok. entry point = 0x00000020
121
---------------------------- registers ----------------------------
x0 /zero=0x00000000  x8 /s0  =0x00000000  x16/a6  =0x00000000  x24/s8  =0xffffffff
x1 /ra  =0x00000054  x9 /s1  =0x00000005  x17/a7  =0x0000000a  x25/s9  =0x00003931
x2 /sp  =0x00000000  x10/a0  =0x00000079  x18/s2  =0x00000079  x26/s10 =0x3fd00000
x3 /gp  =0x00000000  x11/a1  =0x00000011  x19/s3  =0x00003931  x27/s11 =0x00000002
x4 /tp  =0x00000000  x12/a2  =0x00000001  x20/s4  =0x0000082b  x28/t3  =0x00000007
x5 /t0  =0x00000005  x13/a3  =0x00000000  x21/s5  =0x00000004  x29/t4  =0xffffffec
x6 /t1  =0x00000010  x14/a4  =0x00000000  x22/s6  =0xfffffffe  x30/t5  =0x00000014
x7 /t2  =0x00000064  x15/a5  =0x00000000  x23/s7  =0xfffffffa  x31/t6  =0x00000000
------------------------- fp registers ----------------------------
f0 /ft0 =0x00000000  f8 /fs0 =0x3fc00000  f16/fa6 =0x00000000  f24/fs8 =0x7fc00000
f1 /ft1 =0x00000000  f9 /fs1 =0xbe800000  f17/fa7 =0x00000000  f25/fs9 =0x00000000
f2 /ft2 =0x00000000  f10/fa0 =0x00000000  f18/fs2 =0x3fa00000  f26/fs10=0x00000000
f3 /ft3 =0x00000000  f11/fa1 =0x00000000  f19/fs3 =0x3fc80000  f27/fs11=0x00000000
f4 /ft4 =0x00000000  f12/fa2 =0x00000000  f20/fs4 =0x3fd00000  f28/ft8 =0x00000000
f5 /ft5 =0x00000000  f13/fa3 =0x00000000  f21/fs5 =0x40800000  f29/ft9 =0x00000000
f6 /ft6 =0x00000000  f14/fa4 =0x00000000  f22/fs6 =0x402aaaab  f30/ft10=0x00000000
f7 /ft7 =0x00000000  f15/fa5 =0x00000000  f23/fs7 =0x00000000  f31/ft11=0x00000000
fcsr =0x00000011  (frm=0  flags: NV NX)
pc = 0x000000c8
status = ECALL_EXIT   cycles = 85
pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
retired         = 69
CPI             = 1.232
stalls          = 6
forwards        = 50
branches        = 5
mispredicts     = 2
accuracy        = 60.0%
jal             = 1
jalr            = 1
redirects       = 3
squashed        = 6
```

In order:

1. `assembled ... ok. entry point = ...` (from `main()`), then whatever
   the program printed (`121`). After the last cycle `run_batch()` prints a
   newline, which ends the program's last output line (or leaves an empty
   line if it printed nothing).
2. The x registers, column by column (x0-x7 down the first column), each
   as `x<n>/<ABI name>=0x<hex>`.
3. The f registers as raw bit patterns (0x3fc00000 is 1.5, 0x7fc00000
   the canonical NaN), then `fcsr` with `frm` and the flags spelled out.
4. `pc`, then `status` and `cycles`. After a fault the next line is
   `  -> ` and the message; at the cycle limit it is
   `  -> stopped: reached max cycle limit (N)` and the status is
   `RUNNING`.
5. With the pipeline only, the statistics block of
   `pipeline_format_stats()` (note 02).

The course's evaluator parses exactly this text: it compares x1-x31 and
`pc` (and, for floating-point tests, f0-f31 and `fcsr`) and the counters
`cycles`, `retired`, `stalls`, `branches`, `mispredicts`, `jal`, `jalr`,
`redirects`, `squashed` (only `cycles` with `--single-cycle`). `forwards`,
`CPI` and `accuracy` are printed but not graded
(`tests/evaluator/README.md`).

## 12. `--trace`

With `--batch --trace`, `run_batch()` prints one line before every cycle,
`print_stage_line()`, which shows what each stage works on in that cycle
(the number is `cycles + 1`, the cycle about to run):

```
$ ./rvsim tests/programs/timing/straight_line.s --batch --trace | head -4
assembled 'tests/programs/timing/straight_line.s' ok. entry point = 0x00000000
[cycle     1] IF 0x00000000 | ID ---------- | EX ---------- | MEM ---------- | WB ----------
[cycle     2] IF 0x00000004 | ID 0x00000000 | EX ---------- | MEM ---------- | WB ----------
[cycle     3] IF 0x00000008 | ID 0x00000004 | EX 0x00000000 | MEM ---------- | WB ----------
```

Each entry is the pc of the instruction in that stage, or `----------`
for a bubble. For IF it is the address IF fetches next (`fetch_pc`), shown
as a bubble once fetching has stopped (note 02). The single-cycle machine
prints `[cycle     1] EXEC 0x00000000`, the instruction it is about to
execute. Anything the program prints appears in the middle of the trace,
right after the cycle in which the `ecall` executed (in the pipeline:
the cycle it spent in EX).

## 13. The debugger

Without `--batch`, `run_repl()` reads commands. One `step` is one clock
cycle of whichever machine is running.

| Command | What it does |
|---|---|
| `step [n]` | run n cycles (default 1), then print the status and the stage line |
| `run` | run until the program stops or `pc` equals a breakpoint |
| `break <addr>` | set a breakpoint (at most 64; hex or decimal) |
| `clearbreak <addr>` | remove one |
| `regs` | the register dump (x, f, `fcsr`, `pc`) |
| `pipe` | the stage line, as `--trace` prints it, for the next cycle |
| `stats` | the statistics block (pipeline only) |
| `mem <addr> <len>` | hex dump of memory, 16 bytes per line |
| `status` | status and cycle count |
| `help` | list the commands |
| `quit` / `exit` | leave (end of input does too) |

`run` checks the breakpoints after each step against `cpu->pc`. In the
single-cycle machine that is the next instruction to execute. In the
pipeline, `pipeline_step()` sets `cpu->pc` to `fetch_pc` after every
cycle, so a breakpoint stops the run when IF is about to FETCH that
address: the instruction has not executed yet, and the instructions ahead
of it are still in flight. `regs` then shows the x and f registers as of
the last instruction that retired; `fcsr` is the exception, since it is
written in EX and already includes every instruction that has passed EX
(as at a `--max-cycles` stop). A session on
`tests/programs/timing/loop_predictors.s` (input piped in):

```
$ printf 'break 0xc\nrun\npipe\nstep\nmem 0x0 32\nquit\n' | ./rvsim tests/programs/timing/loop_predictors.s
assembled 'tests/programs/timing/loop_predictors.s' ok. entry point = 0x00000000
RISC-V simulator (5-stage pipeline) -- interactive mode ('help' for commands)
status = RUNNING   cycles = 0
(sim) breakpoint set at 0x0000000c
(sim) hit breakpoint at 0x0000000c
status = RUNNING   cycles = 3
(sim) [cycle     4] IF 0x0000000c | ID 0x00000008 | EX 0x00000004 | MEM 0x00000000 | WB ----------
(sim) status = RUNNING   cycles = 4
[cycle     5] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000004 | WB 0x00000000
(sim) ------------------------ memory 0x00000000 --------------------------
0x00000000: 93 02 30 00 13 00 00 00 13 00 00 00 93 82 f2 ff
0x00000010: 13 00 00 00 13 00 00 00 e3 9a 02 fe 93 08 a0 00
(sim)
```

After 3 cycles IF is about to fetch 0xc, and the first instruction,
`addi t0, x0, 3`, has not reached WB yet: `regs` at this point would show
`t0 = 0`. The memory dump shows the machine code, little-endian:
`93 02 30 00` is 0x00300293, `addi t0, x0, 3`, and `13 00 00 00` is
0x00000013, `nop`. Because the pipeline's breakpoint compares the fetch
address, it can also stop at an address that is fetched on a wrong path
and never executed: in `tests/programs/timing/branch_mispredict.s`,
`break 0x10` stops the pipeline after cycle 4 (IF is about to fetch the
wrong-path `addi t1, x0, 99`), while with `--single-cycle` the same
breakpoint is never hit and `run` goes on to the exit.
