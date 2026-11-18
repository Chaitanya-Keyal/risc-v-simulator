# Simulator basics - the handout's design and what changed

## In short

The handout keeps every instruction in one table, the ISA registry. The
decoder finds an entry by bit pattern, the assembler by mnemonic, and the
entry's function does the work. That idea is kept. What changed is what an
entry holds. The handout's function did everything at once (read registers,
compute, touch memory, write back, set the next pc), which a pipeline cannot
split across five stages. Now the function only computes (`compute`, pure:
operands in, results out), and the entry also says which register file each
operand lives in, whether it is a load or store, whether it is a branch, and
which functional unit runs it. `core/exec.c` holds the datapath steps (read
operands, execute, memory access, commit) that both the single-cycle model
and the pipeline call, so both always produce the same state (except lab
2's pipeline with no hazard handling, `--hazard none`, which reads stale
registers on purpose, as the course's reference implementation does).
Display stays out of the engine too: `ui/` is the course's reference `ui/`
(the evaluator swaps it in), which drives either model through the
`SimEngine` interface in `core/sim_engine.h`.

## The handout's design

| Piece | Handout | Concept |
|-------|---------|---------|
| `CPUState` | `regs[32]`, `pc`, `next_pc`, `status`, `cycle_count` | architectural state |
| `cpu_read_reg` / `cpu_write_reg` | the only way to touch registers; x0 reads 0, writes are dropped | hardwired zero |
| `Memory` | a byte array; words assembled little-endian by hand | main memory |
| ISA registry | `{mnemonic, opcode, funct3, funct7, format, execute}` per instruction | instruction decode table |
| decoder | extracts fields, finds the entry, rebuilds the immediate from the format | decode stage |
| `execute_cycle` | fetch, decode, `next_pc = pc + 4`, `execute(cpu, mem, instr)`, `pc = next_pc` | single-cycle datapath |
| assembler | two passes over the same registry | toolchain |

Status codes replace exceptions everywhere: `CPU_ILLEGAL_INSTRUCTION`,
`CPU_MEM_FAULT`, `CPU_ECALL_EXIT`, `CPU_HALTED`. Nothing in `core/`, `isa/` or
`assembler/` calls `exit()`.

## What changed, and why

| Limitation in the handout | Change |
|---------------------------|--------|
| `execute(cpu, mem, instr)` reads registers, computes, accesses memory and writes back in one call, so it cannot be spread over pipeline stages | behaviour is a `ComputeFn` on an `ExecCtx`: inputs `pc`, `imm`, `rm`, `src1..src3`; outputs `result`, `addr`, `store_value`, `taken`, `target`, `fflags`. The engine does the rest. |
| only integer registers | `RegClass` per operand (`rd_class`, `rs1_class`, ...): `REG_INT` or `REG_FP`. `fregs[32]` and `fcsr` were added to `CPUState`. |
| matching on opcode/funct3/funct7 only: `fcvt.w.s` and `fcvt.wu.s`, or `ecall` and `ebreak`, differ only in the rs2 field; FMA keeps a register (rs3) where funct7 would be | each entry gets a `(mask, match)` pair, built by `register_instruction()`; `match_rs2` adds the rs2 field, `FMT_R4` matches only bits 26:25 |
| the pipeline needs to know what an instruction does without running it | metadata: `mem` + `mem_bytes` + `mem_signed`, `ctrl` (branch/jal/jalr), `unit` (functional unit), `has_rm` |
| CSR instructions read and write a CSR as well as registers | a third kind of behaviour, `csr` (a `CsrFn`: `bool f(CPUState*, const DecodedInstr*, ExecCtx*)`): like `compute` it takes its operand in `x.src1` (or the 5-bit immediate) and leaves rd's value in `x.result`, but it may also read and write the CSRs; it returns false (changing nothing) for an illegal access. It runs where `compute` runs (EX in the pipeline, lab sheet 5) |
| `ecall` and `ebreak` need the whole machine | they keep the old `ExecuteFn` signature as `execute`; such instructions are *serializing* and run when they commit (see 02-pipeline.md) |
| `ui/` called `run_batch(cpu, mem, max_cycles)`, so it only knew the single-cycle executor | the course's reference `ui/` (kept byte for byte) takes a `SimEngine` (`core/sim_engine.h`): `step()` one clock cycle, `stage_views()` (what each stage holds, for the trace line), `format_stats()` (the statistics block), `cpu`, `mem`. `machine_engine()` in `machine.c` builds one for either model; our extras (debugger, `--stats`, `--fregs`, ...) are in `app/console.c` |

The handout README's way of adding an instruction still works: a positional
entry `{"mul", 0x33, 0x0, 0x01, FMT_R, exec_mul}` fills `execute`, so it
becomes a serializing instruction with integer operands.

The registry entry for `lw` now reads:

```c
{"lw", OP_LOAD, 0x2, ANY, FMT_I_LOAD, NULL, exec_load,
 .mem = MEM_LOAD, .mem_bytes = 4},
```

and its compute function only produces the address:

```c
static void exec_load(ExecCtx* x) { x->addr = x->src1 + (uint32_t)x->imm; }
```

### Decoding by mask and match

`register_instruction()` (`core/isa_registry.c`) turns the fields into a
mask of the bits that identify the instruction and the value they must have:

| Instruction | mask | match | bits used |
|-------------|------|-------|-----------|
| `lw` | `0x0000707f` | `0x00002003` | opcode, funct3 |
| `add` | `0xfe00707f` | `0x00000033` | opcode, funct3, funct7 |
| `fcvt.wu.s` | `0xfff0007f` | `0xc0100053` | opcode, funct7, rs2 (funct3 is the rounding mode) |

`isa_find_by_encoding(raw)` returns the first entry with
`(raw & mask) == match`. `lw a0, 8(sp)` is `0x00812503`, and
`0x00812503 & 0x707f = 0x2003`. No entry matching means
`ILLEGAL_INSTRUCTION` ("instruction not in the library").

## The memory map

| Addresses | What | Notes |
|-----------|------|-------|
| `0x00000000` .. `size - 1` | main memory (1 MB default) | program and data in source order, then the `sbrk` heap |
| `0xFFF00000` .. `0xFFFFFFFF` | stack segment (1 MB) | `sp` starts at 0, so the first push lands at `0xFFFFFFF0` |
| everything else | unmapped | any access is `MEM_FAULT` |

`locate()` in `core/memory.c` maps an access to one of the two segments. An
access must lie wholly inside one segment; misaligned addresses are fine. All
multi-byte values are assembled byte by byte, little-endian.

## One instruction, end to end (single-cycle model)

`execute_cycle()` in `core/executor.c` for `lw a0, 8(sp)`:

1. **Fetch:** `memory_read_word(mem, pc)` gives `0x00812503`. Out of range
   gives `fault_fetch`.
2. **Decode:** `decode_instruction` finds the `lw` entry and fills
   `DecodedInstr` (`rd = 10`, `rs1 = 2`, `imm = 8`). Unknown words give
   `fault_illegal`. `exec_rounding_mode` checks an FP instruction's rounding
   mode.
3. **Read operands:** `exec_begin` + `exec_read_operands` put
   `regs[sp]` into `x.src1`, using each operand's register class.
4. **Execute:** `exec_execute` calls `h->compute(&x)`, which sets
   `x.addr = src1 + 8`, and ORs `x.fflags` (the FP exception flags, none
   here) into `fcsr`. For a CSR instruction it calls `h->csr` instead.
5. **Memory:** `exec_memory_access` sees `MEM_LOAD`, 4 bytes, and puts the
   word in `x.result`. Out of range gives `fault_memory("lw", addr)`.
6. **Write back:** `exec_commit` writes `x.result` to `a0` and counts the
   instruction.
7. **Next pc:** `pc = x.taken ? x.target : pc + 4`.

The pipeline calls the same functions: step 3 in ID, 4 in EX, 5 in MEM, 6 in
WB. The fault messages come from the same `fault_*` functions, so both
models even fail with the same text.

Serializing instructions (`ecall`, `ebreak`) skip steps 3-6:
`exec_commit_serializing` calls `h->execute(cpu, mem, instr)`, as the
handout did for everything. In the pipeline `ecall` still reads `a7` and
`a0` in ID like source operands (forwarded in EX), and
`exec_commit_ecall()` runs the handler with the values read, as the
reference implementation does.

## The assembler

`assembler/assembler.c` runs two passes over the source:

* **Pass 1** lays the program out: every line's size is known from its
  text (never from a value that may change), and labels get addresses.
  Undefined symbols read as 0 here, because they may be defined further
  down. Pass 1 walks the source again, keeping the symbol table, until a
  walk changes no symbol (usually twice): then a `.equ` constant used before
  its definition, or computed from later labels, has its final value
  everywhere. A check on a value (a CSR number, a fence set) waits until the
  value no longer depends on a symbol that has not settled.
* **Pass 2** encodes, now that every label is known. Undefined symbols are
  errors. If a label lands somewhere else than in pass 1, the layout depended
  on a value not yet known, which is reported; so is a constant whose value
  changed after it was used.

A line goes through `assemble_line()`: strip the comment (`#` or `//`, but not
inside quotes), replace `.eqv` names by their text (`expand_eqvs`), take
`name:` labels (blanks may come before the colon), lowercase the mnemonic,
split the operands on commas outside quotes and parentheses, then hand them
to a directive or to `asm_instruction()`. For an instruction,
`split_spaces()` also splits operands written with spaces instead of commas
(`li a7 4`): a space separates two operands unless it belongs to an
expression (`end - start`), and a register always ends one (`t0 -1`).

| Part | Where | What |
|------|-------|------|
| expressions | `asm_lex.c`, `asm_eval` | recursive descent: `|`, `^`, `&`, shifts, `+ -`, `* / %`, unary `- + ~`, numbers, `'c'`, symbols, `%hi()`, `%lo()` |
| registers | `asm_parse_register` | by register class: `x5`/`t0`/`fp` for integer, `f5`/`ft5` for FP |
| memory operands | `asm_parse_mem_operand` | `imm(reg)` or `(reg)`; a bad name where only a base register fits (`0(s12)`) is an error; anything else is a label or address form |
| real instructions | `asm_instr.c`, `real_instruction` | a switch on the format, with the syntax variants (`jal label`, `jalr rs`, `lw rd, label`, `lw rd, address`, `fence pred, succ`, optional rounding mode) |
| pseudo-instructions | `asm_instr.c`, `pseudos[]` | each expands to fixed real instructions through `emit_named`, mostly the same ones RARS uses; except `li`, always `lui` + `addi` (two instructions, even for a small constant) as in the handout's assembler (RARS: one `addi rd, x0, imm` for a 12-bit constant), and `la`, `lui` + `addi` with the absolute address as in the course's reference implementation (RARS uses `auipc`) |
| directives | `assembler.c`, `directives[]` | data (`.word`, `.float`, `.asciz`, ..., with RARS's `value : count`), `.space`, `.align`, `.equ`/`.set`, `.end`, sections; `.eqv` is handled before the line is split (`d_eqv`) |
| encoding | `asm_instr.c`, `encode` | the decoder in reverse, driven by the format and the entry's fields |

Details worth knowing:

* **Labels bind to the next byte emitted.** A label on its own line waits in
  `pending` until something is emitted. `asm_align_code()` pads to an even
  address before every instruction (one byte after odd-sized data; code
  after data of size 2 mod 4 stays at 2 mod 4, where the handout puts it),
  so `main:` after an odd-length string gets the instruction's address, not
  the padding's. A label still waiting in `.data` when a section directive
  comes is bound there instead, so `msg_end:` measures the string.
* **Branch targets:** a label is turned into an offset from the instruction;
  a plain number is taken as the offset itself, as in the handout. A `.equ`
  constant set from a label counts as a label.
* **`.eqv` is text, `.equ` is a value.** `.eqv CTR t2` makes later lines
  read `t2` where they say `CTR` (RARS's `#define`-like directive), so it
  can stand for a register or a whole instruction. `.equ`/`.set` define a
  symbol with a 64-bit value.
* **Entry point:** `main` if it exists at an even address, else `_start`,
  else the first instruction assembled inside a `.text` section, else 0.

Out-of-range immediates are truncated (as in the handout) with a warning on
stderr. Everything else wrong is an `assembly error (line N): ...`; huge
`.space` or `.align` values fail at once, and expression arithmetic wraps
around instead of overflowing (C leaves signed overflow undefined).
`tests/programs/asm_errors/` pins these messages.

## Syscalls

`ecall` is a serializing instruction whose `execute` is `syscall_ecall()` in
`isa/syscalls.c`. It reads `a7` and does the service (table in the README).
In the pipeline `a7` and `a0` are the values `ecall` read as source operands
(see above), so they go through the hazard unit like any other register.
The numbers follow RARS. Print float (`a7 = 2`) uses `float_to_text()`
(`core/float_text.c`), which prints like Java's `Float.toString`, as RARS
does: the shortest digits that read back as the same float (`3.1415927`),
plain notation from 1e-3 up to 1e7, scientific otherwise (`1.0E7`,
`1.2345E-5`). When one digit would do, two-digit candidates also compete, so
the smallest float prints as `1.4E-45`.

The reads (5, 6, 8, 12) all go through `read_line()`, which takes one whole
line of any length, ending at `\n`, `\r\n` or a lone `\r` like Java's
`readLine` (RARS is written in Java). So each read uses up exactly one line:
read int parses it as a decimal number after stripping what Java's `trim()`
strips, read char returns its first character, read string stores at most
`a1 - 1` characters and adds `\n` if the line was shorter (RARS's rules).

## RV32M

`isa/rv32m.c`. `mul` keeps the low 32 bits of the product; `mulh`,
`mulhsu`, `mulhu` the high 32 bits of the 64-bit product with signed/unsigned
operands. The product is cast to `uint64_t` before `>> 32`, so the result does
not depend on how the compiler shifts negative numbers. Division never traps:

| Case | quotient | remainder |
|------|----------|-----------|
| `x / 0` | -1 (all ones; `divu`: `0xFFFFFFFF`) | `x` |
| `INT32_MIN / -1` (signed overflow) | `INT32_MIN` | 0 |

C leaves both undefined, so `exec_div` and `exec_rem` check them first.

## Demo

```bash
make && make test                                         # every tests/*.s, no warnings
./rvsim tests/sample1_sum_loop.s --batch --single-cycle   # same output as the handout
./rvsim tests/sample1_sum_loop.s --batch --lab 1          # the same: lab 1 is the single-cycle model
./rvsim tests/programs/calls/factorial.s --batch          # recursion with sp starting at 0
./rvsim tests/programs/errors/illegal_word.s --batch      # ILLEGAL_INSTRUCTION with the pc
./rvsim tests/programs/syscalls/print_formats.s --batch   # RARS syscalls
./rvsim tests/programs/algorithms/strings.s --batch --single-cycle --trace | head   # the pc of each cycle
```

Point at `core/isa_registry.h` (the struct) and one table in
`isa/rv32i_base.c`, then `execute_cycle()`.

## Likely viva questions

* **Why a registry instead of a `switch` on the opcode?** One table is the
  single source of truth for the decoder, assembler and disassembler.
  Adding an instruction is one entry; nothing else changes.
* **How does the decoder tell `fcvt.w.s` from `fcvt.wu.s`?** They differ
  only in the rs2 field (0 or 1), so those entries set `match_rs2` and the
  mask includes bits 24:20.
* **Why split `compute` from the rest?** A pipeline does the register read,
  the ALU, the memory access and the write in different cycles. A pure
  function can be called in EX; the engine does the other steps in the other
  stages.
* **Where is x0 enforced?** Only in `cpu_read_reg`/`cpu_write_reg`. The
  pipeline's forwarding also never forwards a "write" to x0
  (`slot_writes`).
* **What happens on `addi sp, sp, -16` at the start?** `sp` is 0, so it
  becomes `0xFFFFFFF0`, which is inside the stack segment.
* **Why is `li` always two instructions, even for `li a7, 10`?** The
  handout's assembler always emits `lui` + `addi`, and the reference
  implementation was built on the handout (its `la` is `lui` + `addi`
  too). RARS uses one `addi rd, x0, imm` for a constant that fits in 12
  bits, but the course's programs write small constants as `addi rd, zero,
  N` anyway (lab sheet 4's `t1_counted_loop.s` does, and with its elided
  ending written the same way it retires the sheet's 37). A fixed size also
  means pass 1 never needs the value, so a label or a constant defined
  later is no special case.
* **How does the assembler handle a forward reference?** Pass 1 uses 0 for
  the unknown label but still knows the instruction's size; pass 2 encodes
  with the real address. A constant defined later can even be used in an
  expression before its definition, because pass 1 walks the source until
  the values stop changing.
* **Why may code start 2 bytes past a word boundary?** The handout places
  code right after the data, and runs it fine there (only an odd address
  breaks `jalr`). Keeping that layout keeps the handout samples' addresses
  the same as the handout's.
* **Why are words assembled byte by byte?** Casting `uint8_t*` to
  `uint32_t*` would break C's alignment and aliasing rules, and the host
  might not be little-endian.

## Likely code changes

| Change | Where |
|--------|-------|
| add an instruction | an entry in a table in `isa/` with a `compute` function; the assembler picks it up |
| add a whole extension | a new `isa/*.c` with a `register_...()` function, called in `main.c`, and the file added to `SRCS` in the Makefile |
| add a pseudo-instruction | a `p_...` function and a row in `pseudos[]` in `assembler/asm_instr.c` (its size may depend on the operand text, never on a value that may change between passes) |
| add a directive | a `d_...` function and a row in `directives[]` in `assembler/assembler.c` |
| add a syscall | a `case` in `syscall_ecall()` in `isa/syscalls.c` |
| initialise `sp` to the top of memory instead | set `cpu.regs[2]` after `cpu_reset()` in `main.c` (the register dump changes) |
| move or resize the stack segment | `STACK_SEGMENT_SIZE` and `locate()` in `core/memory.c` |
| make `.align` mean 2^n like RARS | `d_align()` in `assembler/assembler.c` |
| default memory size | `DEFAULT_MEM_SIZE` in `main.c` |
