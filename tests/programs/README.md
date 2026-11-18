# Test programs

Each `.s` file is a self-checking test: its header comments say what it
exercises, and `@` annotations give the expected final state.

| Annotation | Meaning |
|------------|---------|
| `@expect a0=55 t1=0x37 s2=-1` | integer registers (ABI or `xN` names), decimal or hex |
| `@expect-freg fa0=1.5 ft1=0x7fc00000` | FP registers: hex bits, or a float literal (`nan` = canonical `0x7fc00000`) |
| `@expect-fflags 0x10` | fcsr bits 4:0 at the end |
| `@expect-status ECALL_EXIT` | final status (default `ECALL_EXIT`; also `ILLEGAL_INSTRUCTION`, `MEM_FAULT`, `HALTED`, and `RUNNING` for a program stopped by `--max-cycles`, which only the single-cycle model would reach in the same state) |
| `@expect-output "55\n"` | program output (C escapes; several lines concatenate) |
| `@expect-error "(line 7): ... is too large"` | the assembler must reject the program, with this text in its message (status `ASSEMBLY_ERROR`) |
| `@stdin "42\n"` | program input (C escapes; several lines concatenate); without it stdin is empty |
| `@expect-mem 0x40=0x12345678` | a word at an absolute address in this simulator's layout |
| `@rars yes\|no` | whether the program runs identically in RARS (default `yes`) |
| `@args --max-cycles 200` | extra simulator arguments, added after each configuration's own (so `--latency int=10` changes only the integer unit) |
| `@varies t4 t5` | registers allowed to differ between execution models (they hold cycle counts) |

Only values that do not depend on the memory layout are checked for
`@rars yes` programs (RARS puts text at `0x00400000` and data at
`0x10010000`, this simulator lays everything out flat from address 0), so
they never name registers holding addresses (`sp`, `gp`, `ra`, pointers).
Timing (cycle counts) is never part of an expectation: every simulator
configuration must reach the same final state.

`python3 tests/check_rars.py` verifies every `@rars yes` program against
RARS. The `@rars no` programs are either specific to this simulator
(`prof_syntax/`, `errors/`, `asm_errors/`, the assembler extensions in
`data/expressions.s`, `data/equ_set.s`, `data/expr_wrap.s`,
`csr/forward_constants.s`, `pseudo/forward_address.s`, `pseudo/gnu_forms.s`,
`pseudo/commaless_expressions.s` and `pseudo/unimp.s`, instruction words read
back in `pseudo/encodings.s`, misaligned accesses, GNU operand order in
`csr/gnu_order.s`, lenient input in `syscalls/read_lenient.s`) or cover cases
where RARS 1.6 deviates from the RISC-V spec; their expectations follow the
spec:

| File | RARS 1.6 behaviour | Spec |
|------|--------------------|------|
| `fp/fcvt_ties_even.s` | `fcvt.w.s` rne rounds 2.5 to 3 (also 4.5, 1048576.5) | ties to even: 2 |
| `fp/compare_inf.s` | `flt`/`fle` with an infinite operand give wrong results, e.g. `flt(-inf, inf) = 0` | IEEE ordering |
| `fp/fcvt_invalid_flags.s` | invalid `fcvt.wu.s` of a fractional negative raises NV and NX | NV only |
| `fp/fused_special.s` | `inf * 0 + qNaN` raises no flag; exact zero under rdn is +0 | NV; -0 |
| `fp/underflow_tininess.s` | tininess detected before rounding | after rounding |

## Categories

| Directory | What it covers |
|-----------|----------------|
| `basic/` | every RV32I ALU instruction, shifts, lui/auipc/li, x0, ALU pseudos |
| `memory/` | loads/stores of every width, sign/zero extension, little-endian, arrays, stack locals, misaligned access |
| `control/` | signed/unsigned branches, branch pseudos, loop shapes, jal/jalr/call/tail/jr |
| `calls/` | recursion (factorial, Fibonacci), callee-saved registers, nested calls |
| `rv32m/` | mul/mulh/mulhsu/mulhu, div/divu/rem/remu, divide by zero, overflow |
| `fp/` | RV32F arithmetic, rounding modes, NaN/infinity/zero rules, conversions, fused ops, flags, subnormals |
| `csr/` | Zicsr on fflags/frm/fcsr, the FP CSR pseudos, counters, constants defined later as CSR operands |
| `syscalls/` | print int/float/string/char/hex/binary/unsigned, exit with a code, and the reads (int, float, string, char) on whole input lines as RARS does |
| `hazards/` | RAW chains, load-use, FP dependences, long-latency units, WAW/WAR, a program needing more cycles than its instruction budget |
| `branches/` | predictor workloads: nested loops, periodic patterns, correlated branches, early exits |
| `algorithms/` | sorting, matrix multiply, gcd, sieve, strings, binary search, dot product, Newton, Collatz |
| `data/` | data directives, `value : count`, `.eqv` substitution, `.equ`/`.set` (forward references, label aliases), label syntax and placement, `%hi`/`%lo`, 64-bit expressions and label arithmetic |
| `pseudo/` | the RARS and GNU pseudo-instructions (`sgt`, `sext`/`zext`, `b`, `fgt.s`/`fge.s`, `frsr`/`fssr`, `unimp`, ...), loads/stores at absolute addresses, both `csrw` operand orders, operands without commas, code sizes and encodings (`fence` sets) |
| `prof_syntax/` | the handout's own style: `li reg, label`, `.align n` in bytes, flat layout, code placed right after data (at 2 mod 4 too) |
| `errors/` | illegal instructions, out-of-range accesses, ebreak, bad rounding modes, read-only CSRs, precise faults with slow integer units |
| `asm_errors/` | programs the assembler must reject cleanly (no crash, no hang, the right message and line): huge `.align`/`.space`, bad base registers, `fence` sets, `.eqv`/`.equ` errors, overlong names |
