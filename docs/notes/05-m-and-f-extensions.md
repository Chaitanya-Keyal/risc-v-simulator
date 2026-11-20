# 05. The M and F extensions, and Zicsr

This note covers the three extensions the simulator adds to RV32I: M
(integer multiply and divide, `isa/rv32m.c`), F (single-precision floating
point, `isa/rv32f.c`) and the six Zicsr instructions on the floating-point
control and status register (`isa/zicsr.c`), and how floating point travels
through the 5-stage pipeline. Every instruction is a handler function
registered in the ISA registry, the same way the course's
`isa/rv32i_base.c` registers RV32I. The single-cycle model calls the handler
directly; the pipeline calls the same handler in EX on the operands it has
latched (`run_handler()` in `pipeline/pipeline.c`). So the extensions need
no change to the pipeline beyond what the course's base already provides:
a second register file, unified register numbers and a third source
operand. Every example in this note was run on `./rvsim`, and every value
quoted is what it printed.

## 1. The M extension (`isa/rv32m.c`)

### 1.1 The eight instructions

`register_rv32m()` registers eight R-type instructions. All have opcode
0x33 (the opcode of `add`) and funct7 0x01, which no RV32I instruction
with that opcode uses (they have 0x00, or 0x20 for `sub` and `sra`);
funct3 tells them apart.

| funct3 | instruction | rd receives |
|---|---|---|
| 0 | `mul` | the low 32 bits of rs1 x rs2 |
| 1 | `mulh` | the high 32 bits, both operands signed |
| 2 | `mulhsu` | the high 32 bits, rs1 signed, rs2 unsigned |
| 3 | `mulhu` | the high 32 bits, both operands unsigned |
| 4 | `div` | the signed quotient, rounded toward zero |
| 5 | `divu` | the unsigned quotient |
| 6 | `rem` | the signed remainder, with the sign of the dividend |
| 7 | `remu` | the unsigned remainder |

### 1.2 Products without undefined behaviour

In C, overflow of a signed integer is undefined behaviour, so a product
must never be computed in a signed type that it can overflow.

* `mul` multiplies the two `uint32_t` values that `cpu_read_reg()` returns.
  Unsigned arithmetic wraps modulo 2^32, and the low 32 bits of a product
  are the same whether the operands are read as signed or as unsigned
  (two's complement), so one line serves both:
  `cpu_write_reg(c, i->rd, RS1(c, i) * RS2(c, i));`
* The high halves come from the exact 64-bit product. `exec_mulh()`:

  ```c
  int64_t a = (int32_t)RS1(c, i), b = (int32_t)RS2(c, i);
  cpu_write_reg(c, i->rd, high_word((uint64_t)(a * b)));
  ```

  Both operands are sign-extended to 64 bits; a product of two 32-bit
  signed numbers is at most 2^62 in magnitude, so it fits `int64_t`.
  `exec_mulhsu()` sign-extends rs1 but converts rs2 with `(int64_t)RS2`,
  which zero-extends it (it is a `uint32_t`). That product lies between
  -2^31 x (2^32 - 1) and (2^31 - 1) x (2^32 - 1), inside the range of
  `int64_t`. `exec_mulhu()` multiplies two `uint64_t` that hold 32-bit
  values, which cannot exceed 2^64 - 1.
* `high_word()` shifts a `uint64_t` right by 32. The product is converted
  to unsigned first because shifting a negative signed value right is
  implementation-defined in C; the bits are the same either way, and the
  unsigned shift is defined.

### 1.3 Division

RISC-V division never traps: every case has a defined result. Two cases
are undefined in C (division by zero, and INT_MIN / -1, whose true quotient
2^31 does not fit), so `exec_div()`, `exec_divu()`, `exec_rem()` and
`exec_remu()` test for them before they divide:

| case | `div` | `divu` | `rem` | `remu` |
|---|---|---|---|---|
| x / 0 | -1 (0xffffffff) | 2^32 - 1 (0xffffffff) | x | x |
| INT_MIN / -1 | INT_MIN (0x80000000) | no such case | 0 | no such case |
| any other | a / b toward zero | a / b | a % b | a % b |

Testing first is not a formality. On this x86-64 machine a C program that
divides by zero, or divides INT_MIN by -1, dies with "Floating point
exception" (SIGFPE): that is what the host's divide instruction does. A
simulator that did that would crash, and the course's evaluator gives a run
that crashes 0%. For every other pair of operands C already matches
RISC-V: since C99, `/` truncates toward zero and `%` takes the sign of the
dividend, which is exactly how RISC-V defines `div` and `rem`.

### 1.4 Example

```asm
# RV32M: the four products of -1 and -1 (as 0xffffffff), and the division
# corner cases
main:
    addi   t0, zero, -1          # 0xffffffff
    mul    s0, t0, t0            # low word: 1
    mulh   s1, t0, t0            # signed x signed: (-1)(-1) = 1, high word 0
    mulhsu s2, t0, t0            # signed x unsigned: -(2^32 - 1), high word -1
    mulhu  s3, t0, t0            # (2^32 - 1)^2, high word 0xfffffffe
    addi   t1, zero, 7
    div    s4, t1, zero          # 7 / 0 = -1
    divu   s5, t1, zero          # 7 / 0 = 2^32 - 1
    rem    s6, t1, zero          # 7 % 0 = 7
    remu   s7, t1, zero          # 7 % 0 = 7
    lui    t2, 0x80000           # INT_MIN
    div    s8, t2, t0            # INT_MIN / -1 = INT_MIN
    rem    s9, t2, t0            # INT_MIN % -1 = 0
    addi   t3, zero, -7
    addi   t4, zero, 2
    div    s10, t3, t4           # -7 / 2 = -3 (toward zero)
    rem    s11, t3, t4           # -7 % 2 = -1 (sign of the dividend)
    addi   a7, zero, 10
    ecall
```

Saved as `m.s` and run with `./rvsim m.s --batch`, it ends with

```
s0 = 0x00000001   s1 = 0x00000000   s2 = 0xffffffff   s3 = 0xfffffffe
s4 = 0xffffffff   s5 = 0xffffffff   s6 = 0x00000007   s7 = 0x00000007
s8 = 0x80000000   s9 = 0x00000000   s10 = 0xfffffffd  s11 = 0xffffffff
status = ECALL_EXIT   cycles = 23
```

(the register values are copied out of the dump, which prints four
registers per line). `tests/programs/rv32m/` checks the same corners and
more under all 13 configurations.

### 1.5 Why M needs no change to the pipeline

What the pipeline needs to know about an instruction (which registers it
reads and writes, whether it touches memory, whether it can change the pc)
comes from `control_from_instr()` in `pipeline/control.c`, which works from
the format the instruction was registered with (and, for F, its operand
flags), not from its opcode. Every M instruction is
`FMT_R`, so it gets `src1 = rs1`, `src2 = rs2`, `dst = rd`, exactly like
`add`. EX runs its handler and the result leaves EX in the EX/MEM latch's
`alu_result`, where the forward unit can take it the next cycle, as it
would take the result of `add`. Every instruction spends exactly one cycle
in EX in this design (there are no multi-cycle units), so a `div` costs the
same as an `add`. The example above, 19 instructions, takes 19 cycles in
the single-cycle model, 23 with `--hazard forward` (19 + 4: no stalls, 12
operands forwarded) and 33 with `--hazard stall` (10 stalls).

## 2. The F extension (`isa/rv32f.c`)

### 2.1 Registers hold bit patterns

`CPUState` (in `core/cpu_state.h`, the course's) has
`uint32_t fregs[NUM_REGS]`, documented as "raw IEEE 754 single-precision
bit patterns", and `f0` is a real register (there is no hardwired zero in
the f file). A value becomes a C `float` only for the length of one
arithmetic operation:

```c
static inline float f_of(uint32_t bits) { float f; memcpy(&f, &bits, sizeof f); return f; }
static inline uint32_t bits_of(float f) { uint32_t b; memcpy(&b, &f, sizeof b); return b; }
```

Why bits and not `float`:

* Many instructions must copy 32 bits exactly: `flw`, `fsw`, `fmv.x.w`,
  `fmv.w.x` and the sign injections. A NaN carries a payload and a
  quiet/signalling bit. Moving it through a C `float` value would put the
  bits at the mercy of the host (a conversion, for one, turns a
  signalling NaN into a quiet one). With `uint32_t` nothing can change
  them.
* The register dump, and with it the course's evaluator, compares hex bit
  patterns. Two NaNs or two zeros that compare equal as floats are still
  different results.

Why `memcpy` and not `*(float *)&bits`: reading a `uint32_t` object through
a `float` lvalue breaks C's strict aliasing rule. That is undefined
behaviour, and an optimising compiler may reorder or drop such accesses.
`memcpy` is the defined way to reinterpret bytes, and compilers turn it
into a plain register move.

### 2.2 fcsr: frm and fflags

One 32-bit register, `cpu->fcsr`, of which 8 bits are used:

```
bit   7  6  5 | 4    3    2    1    0
      frm     | NV   DZ   OF   UF   NX
```

`core/cpu_state.h` names the flags (`FFLAG_NX` 0x01, `FFLAG_UF` 0x02,
`FFLAG_OF` 0x04, `FFLAG_DZ` 0x08, `FFLAG_NV` 0x10) and the masks
(`FCSR_FFLAGS_MASK` 0x1f, `FCSR_FRM_SHIFT` 5, `FCSR_FRM_MASK` 7,
`FCSR_MASK` 0xff).

| flag | name | raised when |
|---|---|---|
| NV | invalid operation | there is no meaningful result: 0/0, inf - inf, inf x 0, sqrt of a negative number, a signalling NaN operand, a comparison `flt`/`fle` with any NaN, a conversion to an integer that does not fit |
| DZ | divide by zero | a finite non-zero number divided by zero (the result is an infinity) |
| OF | overflow | the rounded result is too large for a float |
| UF | underflow | the result is tiny and inexact (section 2.10) |
| NX | inexact | the result had to be rounded |

The flags are accrued: `cpu_raise_fflags()` ORs new flags into fcsr and
nothing in the hardware model ever clears one. Software clears them with
the CSR instructions (section 3). frm holds the dynamic rounding mode.

### 2.3 Rounding modes: static and dynamic

| rm | name | rounds |
|---|---|---|
| 0 | `rne` | to nearest, ties to even (the default) |
| 1 | `rtz` | toward zero |
| 2 | `rdn` | down, toward -infinity |
| 3 | `rup` | up, toward +infinity |
| 4 | `rmm` | to nearest, ties away from zero (max magnitude) |
| 5, 6 | | reserved |
| 7 | `dyn` | use frm |

An instruction that rounds carries a 3-bit rm field in its funct3 bits.
The assembler takes it as an optional last operand
(`fadd.s fa0, fa1, fa2, rtz`) and writes `dyn` when there is none, so
`fadd.s fa0, fa1, fa2` means "use frm". These are the *static* mode (in
the instruction) and the *dynamic* mode (in frm). Such instructions are
registered with funct3 = -1 ("don't care") and the flag `IF_HAS_RM`, so the
decoder accepts every rm value and the handler decides.

`rounding_mode()` decides:

```c
uint32_t mode = (i->funct3 == RM_DYN) ? cpu_frm(c) : i->funct3;
if (mode > RM_RMM) {
    c->status = CPU_ILLEGAL_INSTRUCTION;
    ...
    return 0;
}
```

So rm = 5 or 6 in the instruction, or `dyn` while frm holds 5, 6 or 7, makes
the instruction illegal. frm itself may hold any three bits (the CSR
instructions store what they are given); only *using* a reserved mode is
an error. Every handler that rounds (`arith()`, `to_int()`, `from_int()`)
calls `rounding_mode()` before anything else and returns at once if it
fails, so an illegal instruction writes no register and raises no flag.
The test programs `tests/programs/faults/bad_static_rm.s` (rm = 5 planted
with `.word 0x003150d3`) and `tests/programs/faults/bad_frm.s` (frm set to
5, then a `dyn` instruction) both end in `ILLEGAL_INSTRUCTION`, with
`invalid rounding mode 5 in instruction ...` as the message.

### 2.4 Arithmetic on the host FPU

An x86-64 processor implements IEEE 754 single precision in hardware, with
four rounding modes (to nearest even, toward zero, down, up) and the five
exception flags, and C reaches both through `<fenv.h>`. `fp_arith()` uses
them:

```c
feclearexcept(FE_ALL_EXCEPT);
fesetround(host_rounding(rm));
float r = host_float_op(op, a, b, c);
uint32_t raised = host_flags();
fesetround(FE_TONEAREST);
```

* `host_rounding()` maps `rtz`, `rdn`, `rup` to `FE_TOWARDZERO`,
  `FE_DOWNWARD`, `FE_UPWARD`, and both `rne` and `rmm` to `FE_TONEAREST`
  (RMM is corrected afterwards, section 2.5).
* `host_float_op()` performs one of add, sub, mul, div, `sqrtf`, `fmaf` on
  `float` operands. On x86-64 `float` arithmetic is done in single
  precision (`FLT_EVAL_METHOD` is 0), so the result is rounded once, in the
  mode just set. `fmaf` computes a x b + c with a single rounding, which is
  what the fused instructions require; computing `a * b + c` would round
  twice.
* `host_flags()` turns `fetestexcept(FE_ALL_EXCEPT)` into fflags bits
  (`FE_INEXACT` to NX, `FE_UNDERFLOW` to UF, `FE_OVERFLOW` to OF,
  `FE_DIVBYZERO` to DZ, `FE_INVALID` to NV). The host flags are cleared
  before each operation, so `raised` holds exactly this operation's flags,
  which `arith()` then ORs into fcsr.
* The mode is put back to round-to-nearest, so nothing else in the
  simulator runs in a directed mode.

Two things keep the compiler from defeating this. The `Makefile` (the
course's) compiles with `-frounding-math`, which tells GCC that the
rounding mode can change at run time: without it, GCC may assume
round-to-nearest, for example when it folds or simplifies floating-point
expressions. And `host_float_op()` works on `volatile` copies of its
operands. A volatile access is a side effect, which must happen in program
order with respect to the calls around it, so the operands are read after
`fesetround()` has returned and the result is stored before
`fetestexcept()` is called: the operation cannot be moved out from between
them, and it cannot be computed at compile time.

Integer to float (`int_to_fp()`) works the same way: the integer is exact
as a `double` (53 bits of significand hold any 32-bit integer), and the one
narrowing `(float)wide` under the chosen mode is the only rounding.

What the host does not do the RISC-V way is done by hand, on the bits:
RMM, the canonical NaN, the invalid flag of inf x 0 + qNaN, min and max,
comparisons, float to integer, and everything that only moves bits.

### 2.5 RMM: ties away from zero, derived from RNE

`<fenv.h>` has no "ties away" mode. But RMM and RNE round every value to
the same float except a value that lies exactly halfway between two
adjacent floats (a tie): RNE then picks the one whose last significand bit
is 0, RMM the one of larger magnitude. So `fp_arith()` rounds with RNE and
corrects ties:

```c
if (rm == RM_RMM && (raised & FFLAG_NX)) {
    int exact_known;
    double exact = host_double_op(op, a, b, c, &exact_known);
    if (exact_known) r = round_ties_away(r, exact);
}
```

* An exact result (no NX) needs no rounding, so it cannot be a tie.
* `host_double_op()` repeats the operation in `double` and reports whether
  that was exact (`FE_INEXACT` not raised).
* `round_ties_away(rne, exact)` finds the neighbour of the RNE result on
  the side of the exact value (`nextafterf`), computes the midpoint of the
  two (exact in `double`), and if the exact value is that midpoint returns
  whichever of the two has the larger magnitude.

Why an exact `double` is enough. A tie is the midpoint of two adjacent
floats: a float's 24-bit significand plus one more bit, so at most 25
significant bits. A `double` has 53, so every tie is representable as a
`double`. If the `double` computation was inexact, the exact result has
more than 53 significant bits, so it is not a tie, and the RNE result is
already the RMM result: nothing to correct. If it was exact, `exact` is the
true result and the midpoint test decides. (The operands are floats, so a
product or an FMA's product is always exact in `double`; a sum or quotient
may not be, and then, by the argument above, it is not a tie.)

The fix-up also covers a case that Lab Sheet 5's description misses (it
says "Quotients and square roots are never exact ties"): in the subnormal
range a quotient can be a tie. Example 4 in section 2.12 divides
5 x 2^-149 by 2: the exact 2.5 x 2^-149 rounds to
2 x 2^-149 under `rne` and to 3 x 2^-149 under `rmm`. The flags do not
change: OF, UF and NX come out the same for the two choices of a tie, so
the RNE flags are kept.

The same correction is used for integer to float (`int_to_fp()`), where the
`double` is always exact: `fcvt.s.w` of 2^24 + 1 is a tie between 2^24 and
2^24 + 2.

### 2.6 NaNs

* **Quiet and signalling.** A NaN has exponent 255 and a non-zero
  fraction; fraction bit 22 set means quiet, clear means signalling
  (`is_nan_bits()`, `is_snan_bits()`). A signalling NaN as an operand of
  arithmetic raises NV; a quiet one passes through silently.
* **Canonical NaN.** RISC-V requires every NaN that an arithmetic
  instruction produces to be 0x7fc00000, whatever the operands were. The
  host does not: on this machine `0.0f/0.0f` and `sqrtf(-1)` in C give
  0xffc00000, with the sign bit set (the comment at the top of
  `isa/rv32f.c` says so too: "x86 would produce 0xffc00000; C makes no
  promise at all"). `fp_arith()` therefore ends with
  `return is_nan_bits(bits) ? CANONICAL_NAN : bits;`. The bit-moving
  instructions (`fsgnj*`, `fmv.*`, `flw`, `fsw`) are not arithmetic and
  keep any NaN as it is: `fneg.s` of the signalling NaN 0x7fa00000 gives
  0xffa00000 and raises nothing.
* **inf x 0 + qNaN.** For a fused multiply-add with a quiet NaN addend,
  IEEE 754 leaves it to the implementation whether inf x 0 raises invalid.
  RISC-V requires NV. The host's `fmaf` raises nothing (the code's comment
  says "x86 raises nothing", and `fetestexcept(FE_INVALID)` after
  `fmaf(INFINITY, 0.0f, NAN)` confirms it on this machine), so
  `fp_arith()` adds it:

  ```c
  if (op == FOP_FMA && ((isinf(a) && b == 0.0f) || (a == 0.0f && isinf(b)))) {
      raised |= FFLAG_NV;
  }
  ```

  The result is the canonical NaN either way.

### 2.7 Fused multiply-add

All four compute a product and a sum with one rounding at the end. They
differ in signs, and a sign change is a flip of bit 31, done on the
operand before the host computes (flipping a sign never rounds and never
raises a flag):

| instruction | computes | `exec_*` passes to `fmaf` |
|---|---|---|
| `fmadd.s` | rs1 x rs2 + rs3 | a, b, c |
| `fmsub.s` | rs1 x rs2 - rs3 | a, b, c ^ sign |
| `fnmsub.s` | -(rs1 x rs2) + rs3 | a ^ sign, b, c |
| `fnmadd.s` | -(rs1 x rs2) - rs3 | a ^ sign, b, c ^ sign |

The names mislead: `fnmsub` adds rs3 and `fnmadd` subtracts it. The
negation applies to the product, not to the rounded sum, which matters in
the directed modes and for the sign of an exact zero: negating the operands
gives the right answer in both cases, negating the result would not.

These are the only instructions with three sources (`FMT_R4`). funct7 holds
rs3 (bits 31..27) and a 2-bit format field (bits 26..25, 00 for single
precision), so they are registered with funct7 = -1.

### 2.8 Min, max, comparisons, sign injection, classification

None of these rounds, and none takes a rounding mode.

* **`fmin.s`, `fmax.s`** (`min_max()`): a signalling NaN operand raises
  NV; if both operands are NaN the result is the canonical NaN; if one is,
  the result is the other operand (a NaN never wins); two zeros of
  opposite sign compare equal as floats, so for equal operands the code
  looks at the sign bit: `fmin` returns -0 and `fmax` +0. Otherwise the
  smaller or larger operand is returned unchanged.
* **`feq.s`** is a quiet comparison: with a NaN operand the result is 0,
  and NV is raised only if a NaN is signalling. **`flt.s`, `fle.s`** are
  signalling comparisons: any NaN operand gives 0 and raises NV. All three
  write 0 or 1 to an x register. Each tests for NaN on the bits first and
  only then compares the floats; -0 == +0 is true, as the host's `==`
  says.
* **`fsgnj.s`, `fsgnjn.s`, `fsgnjx.s`**: the magnitude bits of rs1 with
  the sign of rs2, the inverted sign of rs2, or the XOR of both signs. Pure
  bit operations: no flags, no NaN rules. The assembler builds `fmv.s`,
  `fneg.s` and `fabs.s` from them with rs1 = rs2.
* **`fclass.s`** writes a one-hot 10-bit mask to an x register, decided
  from the exponent and fraction fields: bit 0 -inf, 1 negative normal,
  2 negative subnormal, 3 -0, 4 +0, 5 positive subnormal, 6 positive
  normal, 7 +inf, 8 signalling NaN, 9 quiet NaN.

### 2.9 Conversions

**Float to integer** (`fp_to_int()`, used by `fcvt.w.s` and `fcvt.wu.s`).
C's float-to-int cast is undefined behaviour when the value does not fit,
and C rounds toward zero only. So:

1. A NaN gives the largest value (0x7fffffff, or 0xffffffff for
   `fcvt.wu.s`) and NV.
2. The value is converted to `double` (exact for every float) and rounded
   to an integral `double` in the instruction's mode: `trunc` (rtz),
   `floor` (rdn), `ceil` (rup), `round` (rmm: ties away from zero) or
   `nearbyint` (rne, in the host's round-to-nearest mode).
3. If that integer is below the lowest representable value the result is
   the lowest one (0x80000000, or 0 for unsigned) and NV; above the
   highest, the highest one and NV. An infinity lands in one of these.
4. Otherwise the result is that integer, with NX if rounding changed the
   value.

An out-of-range conversion raises NV only, not NX as well: the result is
not "the rounded value" at all. And because the range test is made on the
rounded value, a negative value that rounds to zero is a valid
`fcvt.wu.s`: -0.3 under `rtz` gives 0 with NX only, while -1.0 gives 0 with
NV (example 5 below).

**Integer to float** (`int_to_fp()`, used by `fcvt.s.w` and `fcvt.s.wu`):
exact in `double`, rounded once to `float` in the chosen mode, RMM ties
corrected. A 32-bit integer needs up to 32 significant bits and a float
holds 24, so large integers round and raise NX; nothing else is possible
(no overflow, no underflow, no NaN).

### 2.10 Underflow is detected after rounding

IEEE 754 allows tininess (a non-zero result below 2^-126, the smallest
normal float) to be detected before rounding or after it. RISC-V detects it
after rounding: a result is tiny if, rounded to 24 bits as if the exponent
range were unbounded, it is still below 2^-126. UF is raised only for a
result that is tiny and inexact. The simulator takes UF from the host, and
the x86-64 SSE unit also detects tininess after rounding, so they agree.
`tests/programs/fp/underflow_tininess.s` is the deciding case: 0x3f800001 x
0x007fffff is 2^-126 - 2^-172 exactly, below 2^-126, but it rounds up to
2^-126 itself; running it gives `fs0=0x00800000` with flags 0x01 (NX only,
no UF). An exact subnormal product (2^-126 x 0.75) gives 0x00600000 and no
flag at all.

This is a dependence on the host (more in `assumptions.md`): the
simulator's F results and flags are whatever the host FPU and its C
library compute, corrected where RISC-V differs. `tests/check_fp.py`
measures that on the machine it runs on.

### 2.11 Every F instruction

Operands as the assembler accepts them; `[, rm]` is the optional rounding
mode. "f" and "x" are the register files. The flags column lists every
flag the instruction can raise.

| instruction | operands | reads | writes | rm | flags |
|---|---|---|---|---|---|
| `flw` | `fd, imm(rs1)` | x (address) | f | no | none |
| `fsw` | `fs2, imm(rs1)` | x (address), f (data) | memory | no | none |
| `fadd.s`, `fsub.s` | `fd, fs1, fs2[, rm]` | f, f | f | yes | NV OF NX |
| `fmul.s` | `fd, fs1, fs2[, rm]` | f, f | f | yes | NV OF UF NX |
| `fdiv.s` | `fd, fs1, fs2[, rm]` | f, f | f | yes | NV DZ OF UF NX |
| `fsqrt.s` | `fd, fs1[, rm]` | f | f | yes | NV NX |
| `fmadd.s`, `fmsub.s`, `fnmsub.s`, `fnmadd.s` | `fd, fs1, fs2, fs3[, rm]` | f, f, f | f | yes | NV OF UF NX |
| `fsgnj.s`, `fsgnjn.s`, `fsgnjx.s` | `fd, fs1, fs2` | f, f | f | no | none |
| `fmin.s`, `fmax.s` | `fd, fs1, fs2` | f, f | f | no | NV (signalling NaN only) |
| `feq.s` | `rd, fs1, fs2` | f, f | x | no | NV (signalling NaN only) |
| `flt.s`, `fle.s` | `rd, fs1, fs2` | f, f | x | no | NV (any NaN) |
| `fcvt.w.s`, `fcvt.wu.s` | `rd, fs1[, rm]` | f | x | yes | NV or NX, never both |
| `fcvt.s.w`, `fcvt.s.wu` | `fd, rs1[, rm]` | x | f | yes | NX |
| `fmv.x.w` | `rd, fs1` | f | x | no | none |
| `fmv.w.x` | `fd, rs1` | x | f | no | none |
| `fclass.s` | `rd, fs1` | f | x | no | none |

Notes on the flags column. An `flw` or `fsw` outside memory is a
`MEM_FAULT`, not a flag. `fadd.s` and `fsub.s` cannot underflow: two floats
are multiples of 2^-149, so a sum below 2^-126 is a multiple of 2^-149 too,
which is an exact subnormal (no NX, hence no UF). A square root of a float
is never tiny or huge, so `fsqrt.s` raises only NV and NX. An instruction
with a reserved rounding mode raises nothing: it is illegal.

That is 26 instructions. `register_rv32f()` also registers `fmv.x.s` and
`fmv.s.x`, older spellings of `fmv.x.w` and `fmv.w.x`, with the same
encodings; they come after the official names, so the decoder (which
returns the first match) always finds the official ones.

The encodings, as `register_rv32f()` gives them (opcode 0x53 is OP-FP):

| instruction | opcode | funct7 | funct3 | rs2 field |
|---|---|---|---|---|
| `flw` / `fsw` | 0x07 / 0x27 | (immediate) | 2 | (`fsw`: data) |
| `fadd.s` `fsub.s` `fmul.s` `fdiv.s` | 0x53 | 0x00 0x04 0x08 0x0c | rm | fs2 |
| `fsqrt.s` | 0x53 | 0x2c | rm | 0 |
| `fsgnj.s` `fsgnjn.s` `fsgnjx.s` | 0x53 | 0x10 | 0 1 2 | fs2 |
| `fmin.s` `fmax.s` | 0x53 | 0x14 | 0 1 | fs2 |
| `fle.s` `flt.s` `feq.s` | 0x53 | 0x50 | 0 1 2 | fs2 |
| `fcvt.w.s` `fcvt.wu.s` | 0x53 | 0x60 | rm | 0 1 |
| `fcvt.s.w` `fcvt.s.wu` | 0x53 | 0x68 | rm | 0 1 |
| `fmv.x.w` `fclass.s` | 0x53 | 0x70 | 0 1 | 0 |
| `fmv.w.x` | 0x53 | 0x78 | 0 | 0 |
| `fmadd.s` `fmsub.s` `fnmsub.s` `fnmadd.s` | 0x43 0x47 0x4b 0x4f | rs3 and format (any) | rm | fs2 |

Where the rs2 field is part of the opcode (`fsqrt.s`, the conversions, the
moves, `fclass.s`) the instruction is registered with `IF_RS2_FIXED` and the
value, and `isa_find_by_opcode()` compares it.

### 2.12 Worked examples

Each program below was assembled and run as shown; the values are copied
from the register dump. `frflags rd` reads the flags into an x register and
`fsflagsi 0` clears them (section 3).

**Example 1: 0.1 + 0.2 under each rounding mode.**

```asm
# 0.1 + 0.2 under each static rounding mode; s0..s4 = the flags of each
.data
vals:   .float 0.1, 0.2
.text
.globl main
main:
    la     a0, vals
    flw    fa0, 0(a0)
    flw    fa1, 4(a0)
    fadd.s ft0, fa0, fa1, rne
    frflags s0
    fsflagsi 0
    fadd.s ft1, fa0, fa1, rtz
    frflags s1
    fsflagsi 0
    fadd.s ft2, fa0, fa1, rdn
    frflags s2
    fsflagsi 0
    fadd.s ft3, fa0, fa1, rup
    frflags s3
    fsflagsi 0
    fadd.s ft4, fa0, fa1, rmm
    frflags s4
    addi   a7, zero, 10
    ecall
```

Saved as `add_modes.s` and run with
`./rvsim add_modes.s --batch --single-cycle`, it ends with these values:

| register | value | |
|---|---|---|
| `fa0` | 0x3dcccccd | 0.1 as a float: 0.100000001490116119384765625 |
| `fa1` | 0x3e4ccccd | 0.2 as a float: 0.20000000298023223876953125 |
| `ft0` (rne) | 0x3e99999a | 0.300000011920928955078125 |
| `ft1` (rtz) | 0x3e999999 | 0.2999999821186065673828125 |
| `ft2` (rdn) | 0x3e999999 | |
| `ft3` (rup) | 0x3e99999a | |
| `ft4` (rmm) | 0x3e99999a | |
| `s0`..`s4` | 0x00000001 each | NX |

The exact sum of the two floats is 0.300000004470348358154296875, which
lies 3/4 of the way from 0x3e999999 to 0x3e99999a (one unit in the last
place apart). The nearest float is therefore 0x3e99999a (rne and rmm: no
tie, so they agree), toward zero and downward give 0x3e999999, upward
0x3e99999a. Every mode is inexact. (The decimal expansions were computed
from the bit patterns with Python's `fractions.Fraction`.) The rne result
happens to be the float nearest to 0.3 itself (`.float 0.3` assembles to
0x3e99999a too), so in single precision the familiar "0.1 + 0.2 is not 0.3"
of double precision does not show under rne; it does under rtz and rdn.

**Example 2: 1/3, division by zero, 0/0, sqrt(-1), overflow.**

```asm
# 1/3, 1/0, 0/0, sqrt(-1), FLT_MAX + FLT_MAX: result in an f register,
# flags of each operation in s1..s5
.data
vals:   .float 1.0, 3.0, 0.0, -1.0
big:    .word 0x7f7fffff
.text
.globl main
main:
    la     t0, vals
    flw    ft0, 0(t0)        # 1.0
    flw    ft1, 4(t0)        # 3.0
    flw    ft2, 8(t0)        # 0.0
    flw    ft3, 12(t0)       # -1.0
    flw    ft4, 16(t0)       # FLT_MAX
    fdiv.s fs1, ft0, ft1     # 1/3
    frflags s1
    fsflagsi 0
    fdiv.s fs2, ft0, ft2     # 1/0
    frflags s2
    fsflagsi 0
    fdiv.s fs3, ft2, ft2     # 0/0
    frflags s3
    fsflagsi 0
    fsqrt.s fs4, ft3         # sqrt(-1)
    frflags s4
    fsflagsi 0
    fadd.s fs5, ft4, ft4     # FLT_MAX + FLT_MAX
    frflags s5
    fdiv.s fs6, ft0, ft1, rtz   # 1/3 rounded toward zero
    addi   a7, zero, 10
    ecall
```

| operation | result | flags |
|---|---|---|
| 1/3 (rne, from frm = 0) | `fs1 = 0x3eaaaaab` | `s1 = 0x01` NX |
| 1/0 | `fs2 = 0x7f800000` (+inf) | `s2 = 0x08` DZ |
| 0/0 | `fs3 = 0x7fc00000` (canonical NaN) | `s3 = 0x10` NV |
| sqrt(-1) | `fs4 = 0x7fc00000` | `s4 = 0x10` NV |
| FLT_MAX + FLT_MAX | `fs5 = 0x7f800000` (+inf) | `s5 = 0x05` OF NX |
| 1/3 (rtz) | `fs6 = 0x3eaaaaaa` | |

The dump ends with `fcsr =0x00000005  (frm=0  flags: OF NX)`. 1/3 is
0.0101... in binary, which never ends; rne rounds the last kept bit up
(...ab), rtz drops the rest (...aa). Overflow always comes with NX: an
infinity is not the exact sum.

**Example 3: conversions of 2.5 and -2.5, and a tie in an addition.**

```asm
# fcvt.w.s of 2.5 and -2.5 under every static mode (s1..s5, s6..s10),
# then the tie 1 + 2^-24 added under rne and rmm (fs0, fs1)
.data
vals:   .float 2.5, -2.5, 1.0
tiny:   .word 0x33800000          # 2^-24
.text
.globl main
main:
    la       t0, vals
    flw      ft0, 0(t0)
    flw      ft1, 4(t0)
    flw      ft2, 8(t0)
    flw      ft3, 12(t0)
    fcvt.w.s s1, ft0, rne
    fcvt.w.s s2, ft0, rtz
    fcvt.w.s s3, ft0, rdn
    fcvt.w.s s4, ft0, rup
    fcvt.w.s s5, ft0, rmm
    fcvt.w.s s6, ft1, rne
    fcvt.w.s s7, ft1, rtz
    fcvt.w.s s8, ft1, rdn
    fcvt.w.s s9, ft1, rup
    fcvt.w.s s10, ft1, rmm
    frflags  s11
    fsflagsi 0
    fadd.s   fs0, ft2, ft3, rne
    fadd.s   fs1, ft2, ft3, rmm
    fsub.s   fs2, ft2, ft3, rne    # 1 - 2^-24 is exact: no tie
    fsub.s   fs3, ft2, ft3, rmm
    addi     a7, zero, 10
    ecall
```

| | rne | rtz | rdn | rup | rmm |
|---|---|---|---|---|---|
| `fcvt.w.s` 2.5 | 2 | 2 | 2 | 3 | 3 |
| `fcvt.w.s` -2.5 | -2 (0xfffffffe) | -2 | -3 (0xfffffffd) | -2 | -3 |

`s11 = 0x01`: all ten conversions are inexact, none invalid. 2.5 is a tie
between 2 and 3: rne picks the even one, 2, and rmm the one further from
zero, 3. (A rounding that gives 3 under rne is rounding half away from
zero, which is RMM, not RNE.)

1 + 2^-24 is exactly halfway between 1.0 and the next float, 1 + 2^-23:
`fs0 = 0x3f800000` (rne: 1.0, whose last bit is even) and
`fs1 = 0x3f800001` (rmm: away from zero). 1 - 2^-24 needs only 24
significant bits, so it is a float: `fs2 = fs3 = 0x3f7fffff`, and the two
subtractions add no flag.

**Example 4: a quotient that is a tie.**

```asm
# a subnormal quotient that is a tie: 5 x 2^-149 / 2 = 2.5 x 2^-149
.data
vals:   .word 0x00000005
        .float 2.0
.text
.globl main
main:
    la     t0, vals
    flw    ft0, 0(t0)
    flw    ft1, 4(t0)
    fdiv.s fs0, ft0, ft1, rne
    frflags s0
    fsflagsi 0
    fdiv.s fs1, ft0, ft1, rmm
    frflags s1
    addi   a7, zero, 10
    ecall
```

`fs0 = 0x00000002` and `fs1 = 0x00000003`, both with flags 0x03 (UF NX).
The spacing of subnormal floats is 2^-149, so 2.5 x 2^-149 is a tie: RNE
goes to the even neighbour (2), RMM away from zero (3). The `double`
quotient is exact, so `round_ties_away()` finds the tie.

**Example 5: float to integer, saturation, NV versus NX.**

```asm
# float -> integer: saturation, NV versus NX; s-registers hold results,
# a-registers the flags of each conversion
.data
vals:   .float -1.0, -0.3, 3e9
        .word 0x7fc00000, 0xff800000     # quiet NaN, -inf
.text
main:
    la        t0, vals
    flw       ft0, 0(t0)       # -1.0
    flw       ft1, 4(t0)       # -0.3
    flw       ft2, 8(t0)       # 3e9
    flw       ft3, 12(t0)      # NaN
    flw       ft4, 16(t0)      # -inf
    fcvt.wu.s s0, ft0, rtz     # -1.0 to unsigned
    frflags   a0
    fsflagsi  0
    fcvt.wu.s s1, ft1, rtz     # -0.3 to unsigned
    frflags   a1
    fsflagsi  0
    fcvt.w.s  s2, ft2, rtz     # 3e9 to signed
    frflags   a2
    fsflagsi  0
    fcvt.wu.s s3, ft2, rtz     # 3e9 to unsigned
    frflags   a3
    fsflagsi  0
    fcvt.w.s  s4, ft3, rtz     # NaN to signed
    fcvt.wu.s s5, ft3, rtz     # NaN to unsigned
    fcvt.w.s  s6, ft4, rtz     # -inf to signed
    fcvt.wu.s s7, ft4, rtz     # -inf to unsigned
    frflags   a4
    addi      a7, zero, 10
    ecall
```

| conversion | result | flags |
|---|---|---|
| `fcvt.wu.s` -1.0 | `s0 = 0x00000000` | `a0 = 0x10` NV |
| `fcvt.wu.s` -0.3 | `s1 = 0x00000000` | `a1 = 0x01` NX |
| `fcvt.w.s` 3e9 | `s2 = 0x7fffffff` | `a2 = 0x10` NV |
| `fcvt.wu.s` 3e9 | `s3 = 0xb2d05e00` (3000000000) | `a3 = 0x00` |
| `fcvt.w.s` NaN, `fcvt.wu.s` NaN | `s4 = 0x7fffffff`, `s5 = 0xffffffff` | |
| `fcvt.w.s` -inf, `fcvt.wu.s` -inf | `s6 = 0x80000000`, `s7 = 0x00000000` | `a4 = 0x10` NV (all four) |

3e9 is exactly a float (3000000000 = 5859375 x 2^9), so its unsigned
conversion raises nothing; it does not fit a signed 32-bit integer, so the
signed one saturates.

**Example 6: the fused multiply-adds, and inf x 0 + qNaN.**

```asm
# the four fused multiply-adds on a = 2, b = 3, c = 1; then inf * 0 + qNaN
.data
vals:   .float 2.0, 3.0, 1.0, 0.0
        .word 0x7f800000, 0x7fc00000     # +inf, quiet NaN
.text
main:
    la        t0, vals
    flw       fa0, 0(t0)       # a = 2
    flw       fa1, 4(t0)       # b = 3
    flw       fa2, 8(t0)       # c = 1
    flw       fa3, 12(t0)      # 0
    flw       fa4, 16(t0)      # +inf
    flw       fa5, 20(t0)      # qNaN
    fmadd.s   fs0, fa0, fa1, fa2     #  a*b + c =  7
    fmsub.s   fs1, fa0, fa1, fa2     #  a*b - c =  5
    fnmsub.s  fs2, fa0, fa1, fa2     # -a*b + c = -5
    fnmadd.s  fs3, fa0, fa1, fa2     # -a*b - c = -7
    frflags   s0                     # all exact: 0
    fmadd.s   fs4, fa4, fa3, fa5     # inf * 0 + qNaN
    frflags   s1
    fsflagsi  0
    fadd.s    fs5, fa5, fa2          # qNaN + 1: quiet, no flag
    frflags   s2
    addi      a7, zero, 10
    ecall
```

`fs0 = 0x40e00000` (7.0), `fs1 = 0x40a00000` (5.0), `fs2 = 0xc0a00000`
(-5.0), `fs3 = 0xc0e00000` (-7.0), `s0 = 0`. `fs4 = 0x7fc00000` with
`s1 = 0x10` (NV, the RISC-V rule), and `fs5 = 0x7fc00000` with `s2 = 0`: a
quiet NaN operand of ordinary arithmetic gives the canonical NaN without a
flag.

**Example 7: min, max, comparisons, sign injection, classification.**

```asm
# fmin/fmax, comparisons and fclass on special values; flags after each
# group are read with frflags and cleared with fsflagsi 0
.data
vals:   .word 0x80000000, 0x00000000     # -0, +0
        .word 0x7fc00000, 0x7fa00000     # quiet NaN, signalling NaN
        .float 1.0
.text
main:
    la        t0, vals
    flw       ft0, 0(t0)       # -0
    flw       ft1, 4(t0)       # +0
    flw       ft2, 8(t0)       # qNaN
    flw       ft3, 12(t0)      # sNaN
    flw       ft4, 16(t0)      # 1.0
    fmin.s    fs0, ft0, ft1    # -0
    fmax.s    fs1, ft0, ft1    # +0
    fmin.s    fs2, ft2, ft4    # qNaN ignored: 1.0, no flag
    frflags   s0
    fmin.s    fs3, ft3, ft4    # sNaN ignored: 1.0, but NV
    frflags   s1
    fsflagsi  0
    fmax.s    fs4, ft2, ft2    # two NaNs: canonical NaN
    feq.s     a0, ft2, ft4     # quiet compare with a qNaN: 0, no flag
    frflags   s2
    flt.s     a1, ft2, ft4     # signalling compare: 0, NV
    frflags   s3
    fsflagsi  0
    feq.s     a2, ft0, ft1     # -0 == +0: 1
    fneg.s    fs5, ft3         # bit operation on a sNaN: 0xffa00000, no flag
    frflags   s4
    fclass.s  a3, ft0          # -0: bit 3
    fclass.s  a4, ft3          # sNaN: bit 8
    fclass.s  a5, ft2          # qNaN: bit 9
    addi      a7, zero, 10
    ecall
```

| | result | | result |
|---|---|---|---|
| `fs0` fmin(-0, +0) | 0x80000000 | `fs1` fmax(-0, +0) | 0x00000000 |
| `fs2` fmin(qNaN, 1) | 0x3f800000, `s0 = 0` | `fs3` fmin(sNaN, 1) | 0x3f800000, `s1 = 0x10` |
| `fs4` fmax(qNaN, qNaN) | 0x7fc00000 | `a0` feq(qNaN, 1) | 0, `s2 = 0` |
| `a1` flt(qNaN, 1) | 0, `s3 = 0x10` | `a2` feq(-0, +0) | 1 |
| `fs5` fneg(sNaN) | 0xffa00000, `s4 = 0` | `a3`, `a4`, `a5` fclass | 0x008, 0x100, 0x200 |

`tests/programs/labsheets/t3_special_values.s` checks the whole special-value
table of lab sheet 5's appendix the same way, and `tests/programs/fp/` has
one program per instruction family.

### 2.13 How `tests/check_fp.py` checks all of this

`check_fp.py` does not trust the simulator or the host. For each of 24
instructions (all F instructions except `flw` and `fsw`, which only move
bits and which the generated programs use themselves to load operands and
store results) it has a model written from the specification, in Python,
on exact rational numbers (`fractions.Fraction`): the operands become exact
values, the operation is done exactly, and `round_float()` rounds the exact
result once, by IEEE 754's rules, with tininess detected after rounding.
Square roots use `math.isqrt` and a sticky bit. The NaN, min/max,
comparison and conversion rules are the RISC-V ones.

Operands: for every instruction 5000 vectors by default, of which the
first are directed (zeros, infinities, NaNs of both kinds, the ends of the
subnormal and normal ranges and their neighbours, exact ties, results one
unit in the last place around the overflow and underflow thresholds,
cancellations) and the rest are seeded random ones built to be hard
(products next to a tie, addends far below a product, subnormal results).

The vectors go into assembly programs as tables. For every table and
rounding mode, two loops run all the vectors: one with the mode in the
instruction while frm holds a different mode (static rounding), one with
no mode in the instruction and frm set to the mode by `fsrmi` (dynamic
rounding). The two loops also bring the operands in differently (by `flw`
well ahead, or through x registers and `fmv.w.x` with the last operand
loaded right before the instruction), so that the pipeline forwards and
stalls on them in different ways; an instruction without a rounding mode
runs once in each of the two layouts. The flags are cleared with
`fsflagsi 0` before each operation and read with `frflags` after it; the
program compares result and flags with the table and reports mismatches
through the print system call. The programs run on the single-cycle model,
and every fourth vector also on the pipeline with the forward and with the
stall unit. The run in `make check` ends:

```
single-cycle             760000 results, 0 wrong
pipeline, forwarding     190000 results, 0 wrong
pipeline, stalling       190000 results, 0 wrong
1140000/1140000 floating-point results match exact arithmetic (24 instructions, seed 1, 2.6 s)
```

(the time varies). With `-v` it lists, per instruction, the vectors and
how many are directed; with `--inject N` it corrupts N expected values per
program and checks that every one is reported, which tests the checker
itself (`--count 500 --inject 3` reported 24/24).

What it proves: on the machine where it runs, for every one of these
vectors, every rounding mode, static and dynamic rounding, and in all three
models, the result bits and the flags are exactly what the specification
says. What it cannot prove: other operands (the space is too large to
test exhaustively), another host (the results come from the host's FPU and
C library, so it must be rerun there), or a misreading of the specification
that the model and the implementation share. The last is why the
hand-written programs in `tests/programs/fp/` are also run in RARS
(`tests/check_rars.py`, where RARS follows the specification) and why the
course's lab 5 sample tests are compared too (`evaluation.md`).

## 3. Zicsr (`isa/zicsr.c`)

### 3.1 Three CSRs, one register

Only the three floating-point CSRs exist, and all three are views of
`cpu->fcsr`. `csr_field()` gives each one's position:

| CSR | number | what it is | shift, mask |
|---|---|---|---|
| `fflags` | 0x001 | fcsr bits 4..0 | 0, 0x1f |
| `frm` | 0x002 | fcsr bits 7..5 | 5, 0x7 |
| `fcsr` | 0x003 | bits 7..0 | 0, 0xff |

The decoder puts the 12-bit CSR number (bits 31..20) in `i->imm`, unsigned.

### 3.2 Read, then write

`csr_access()` implements all six instructions:

```c
uint32_t old = (c->fcsr >> shift) & mask;
if (write) {
    uint32_t value = old;
    switch (op) {
        case CSR_OP_WRITE: value = src;        break;
        case CSR_OP_SET:   value = old | src;  break;
        case CSR_OP_CLEAR: value = old & ~src; break;
    }
    c->fcsr = (c->fcsr & ~(mask << shift)) | ((value & mask) << shift);
}
cpu_write_reg(c, i->rd, old);
```

* rd always receives the **old** value of the CSR. The source register
  was read before the call, so `csrrw t0, fcsr, t0` swaps correctly.
* `csrrw`/`csrrwi` write the source; `csrrs`/`csrrsi` set the bits that
  are 1 in the source; `csrrc`/`csrrci` clear them.
* Bits the CSR does not have are dropped (`value & mask`): writing 0x1ff
  to fcsr stores 0xff, writing 9 to frm stores 1.
* `csrrs`, `csrrc` and their immediate forms do not write at all when the
  source is `x0` or the immediate is 0 (`exec_csrrs()` passes
  `i->rs1 != 0` as `write`). That is the RISC-V rule; it lets
  `csrrs rd, csr, x0` be a pure read. With these three CSRs the difference
  is not visible (setting or clearing no bits writes back the same value),
  but on a CSR with side effects on write it would be.
* In the immediate forms the rs1 field *is* the 5-bit unsigned immediate.
  That is why `control_from_instr()` gives `FMT_CSRI` instructions no source
  register: they depend on no register.

### 3.3 The pseudo-instructions

The assembler (the course's) expands each of these into one real
instruction. The table was checked by assembling each form next to its
expansion and comparing the words in memory with the debugger's `mem`
command: every pair is identical.

| written | assembled as | word for the operands shown |
|---|---|---|
| `frcsr t0` | `csrrs t0, fcsr, x0` | 0x003022f3 |
| `fscsr t1` | `csrrw x0, fcsr, t1` | 0x00331073 |
| `fscsr t0, t1` | `csrrw t0, fcsr, t1` | 0x003312f3 |
| `frrm t0` | `csrrs t0, frm, x0` | 0x002022f3 |
| `fsrm t1` | `csrrw x0, frm, t1` | 0x00231073 |
| `frflags t0` | `csrrs t0, fflags, x0` | 0x001022f3 |
| `fsflags t1` | `csrrw x0, fflags, t1` | 0x00131073 |
| `fsrmi 3` | `csrrwi x0, frm, 3` | 0x0021d073 |
| `fsrmi t0, 4` | `csrrwi t0, frm, 4` | 0x002252f3 |
| `fsflagsi 0` | `csrrwi x0, fflags, 0` | 0x00105073 |

`fsrm`, `fsflags`, `fscsr`, `fsrmi` and `fsflagsi` all accept an optional
destination first, as `fscsr t0, t1` shows. The assembler also has
`csrr rd, csr`, `csrw csr, rs`, `csrs`, `csrc`, `csrwi`, `csrsi`, `csrci`
(`csrrs`/`csrrw`/... with x0), and `fmv.s`, `fneg.s`, `fabs.s`, which
become `fsgnj.s`, `fsgnjn.s`, `fsgnjx.s` with the source register named
twice (0x20b58553, 0x20b59553, 0x20b5a553 for `fa0, fa1`).
`tests/programs/assembler/alias_words.s` compares all of them inside a
running program.

### 3.4 Unknown CSRs

Any other CSR number makes the instruction illegal, even a pure read:
`csr_access()` sets `CPU_ILLEGAL_INSTRUCTION` with the message
`unknown CSR 0x... at pc=0x... (only fflags, frm and fcsr exist)` and
returns before writing anything. The assembler accepts any number from 0 to
0xfff, so the error appears when the instruction runs.
`tests/programs/faults/unknown_csr.s` reads 0xc02 (the retired-instruction
counter of machines that have one) and stops there.

### 3.5 Example

```asm
# fcsr = frm (bits 7..5) + fflags (bits 4..0); the CSRs are views of it
.text
main:
    fsrmi    t0, 3           # t0 = old frm (0); frm = 3 (rup)
    fsflagsi t1, 0x11        # t1 = old fflags (0); fflags = NV | NX
    frcsr    t2              # t2 = fcsr = 3 << 5 | 0x11 = 0x71
    addi     a0, zero, 0x1ff
    csrrw    t3, fcsr, a0    # t3 = 0x71; fcsr = 0x1ff & 0xff = 0xff
    addi     a1, zero, 0x0c
    csrrc    t4, fflags, a1  # t4 = 0x1f; clear DZ and OF -> fflags = 0x13
    csrrsi   t5, frm, 0      # uimm 0: read only, t5 = 7
    frcsr    t6              # 0xf3
    addi     a7, zero, 10
    ecall
```

Saved as `csr.s` and run on the pipeline (`./rvsim csr.s --batch`), it
ends with `t0 = 0`, `t1 = 0`, `t2 = 0x71`, `t3 = 0x71`, `t4 = 0x1f`,
`t5 = 7`, `t6 = 0xf3`, and the dump's
`fcsr =0x000000f3  (frm=7  flags: NV UF NX)`. frm now holds 7, which is
`dyn` itself: an FP instruction that took its mode from frm would now be
illegal.

## 4. Floating point in the pipeline

### 4.1 One register-number space

`pipeline/control.h` (the course's) numbers registers in one space: x1..x31
are 1..31, f0..f31 are 32..63, and x0 is `REG_NONE` (reading it depends on
no instruction, writing it produces nothing). `control_from_instr()` turns
each register field into such a number with `operand()`:

```c
static inline int operand(uint32_t r, uint32_t flags, uint32_t fp_flag) {
    if (flags & fp_flag) return REG_FP_BASE + (int)(r & 0x1F);
    return reg_or_none(r);
}
```

where the flag is the handler's `IF_RD_FP`, `IF_RS1_FP`, `IF_RS2_FP` or
`IF_RS3_FP` from `register_rv32f()`. `flw` has `IF_RD_FP` (its address
base is an x register, its destination an f register); `fsw` has
`IF_RS2_FP` (the stored data); `feq.s` reads two f registers and writes an
x register; `fcvt.s.w` the reverse. `unified_read()` and `unified_write()`
pick the register file from the number.

Because x5 is 5 and f5 is 37, the two files never alias, and the hazard
units need nothing new: `pipeline/hazard_stall.c` and
`pipeline/hazard_forward.c` compare the `src1`/`src2`/`src3` of one
instruction with the `dst` of another, and an f register dependence is
just a match between two numbers above 31. The
forwarding paths carry 32-bit values without knowing whether they are
integers or float bit patterns. `tests/programs/timing/fp_load_use.s` shows
an `flw` followed by an `fadd.s` that uses it: one load-use stall, then
the value from MEM/WB, exactly as for `lw`.

### 4.2 The third source

`FMT_R4` instructions get `src3 = rs3`. ID reads it into the ID/EX latch's
`src3_val`, the hazard units include `src3` in their `reads()` test, the
forward unit chooses `fwd3` for it, and EX passes the three operands to the
handler. `tests/programs/timing/fused_third_operand.s` loads the addend
right before the `fmadd.s`: with `--hazard forward` that is 1 stall and 16
cycles for 11 instructions, with `--hazard stall` 8 stalls and 23 cycles,
and both compute 0x41200000 (2 x 3 + 4 = 10). With `--hazard none` the
`fmadd.s` reads `ft1` and `ft2` before their loads have written them, so
both are still 0 and the result is 0 whatever `ft0` holds (its load has
written it, through a stale base address), as it must be without a hazard
unit.

### 4.3 Loads and stores go through MEM

In the pipeline the `flw` and `fsw` handlers are never called. Like every
load and store, they are recognised by `ctrl.mem_op`: EX computes the
address (`operand[0] + imm`) and, for a store, the data
(`operand[1]`, here the f register's bits); MEM reads or writes 4 bytes
(`mem_size` from funct3 = 2); WB writes a loaded value to `dst`, which for
`flw` is an f number. The handlers are what the single-cycle model runs,
and the two agree on every test.

### 4.4 fcsr is read and written in EX, in program order

fcsr is not a register in the unified numbering, so the hazard units do not
see it. Instead `run_handler()` gives the handler a scratch `CPUState` with
the current fcsr and copies it back afterwards:

```c
scratch.fcsr = cpu->fcsr;
...
d->handler->execute(&scratch, mem, &instr);
...
/* fcsr is read and written here, in EX, in program order: ... */
cpu->fcsr = scratch.fcsr;
```

Instructions pass through EX one at a time and in program order. So when
an instruction reads fcsr in EX (an FP instruction reading frm, `frflags`
reading the flags), every older instruction has already updated fcsr in EX,
and no younger one has. There is nothing to forward and nothing to stall
for: a `frflags` right after an `fdiv.s` sees the `fdiv.s`'s flags, and an
`fadd.s` right after `fsrmi` rounds with the new mode.

What makes this safe is that no instruction that is later discarded, by a
fault, the exit or a wrong guess, ever changes fcsr: every instruction that
updates fcsr in EX also retires (unless `--max-cycles` stops the run first,
see below). The order of `pipeline_step()` guarantees it:

1. **Wrong-path instructions never reach EX.** Branches and `jalr` resolve
   in EX; the instructions fetched after a wrong guess are then in IF and
   ID, and are squashed in that same cycle.
2. **A fault found in EX** (an illegal rounding mode, an unknown CSR):
   `run_handler()` returns before the line `cpu->fcsr = scratch.fcsr`, so
   the faulting instruction leaves fcsr as it was, and `o->stop` squashes
   ID and IF and stops fetching.
3. **A fault found in MEM** (a load or store outside memory) is detected
   in the same cycle in which the next instruction is in EX. MEM is
   evaluated before EX, and if it faults `pipeline_step()` does not call
   `stage_ex()` at all:

   ```c
   if (stage_mem(p, mem)) {
       p->ex_mem.valid = 0;
       o.stop = 1;
   } else {
       stage_ex(p, cpu, mem, &cur, &hz, &o);
   }
   ```

   So the younger instruction never changes fcsr.
4. **A fault found in IF or ID** is carried in the latch; when it reaches
   EX, `stage_ex()` sets `o->stop` and runs nothing.
5. **The exit** (`ecall` with a7 = 10) sets `exit_requested` and `o->stop`
   in EX; nothing behind it is ever executed.
6. **WB** raises a fault or the exit and returns from `pipeline_step()`
   before MEM and EX run in that cycle.

`tests/programs/faults/load_fault_fcsr.s` is the case of point 3: a `lw`
outside memory followed by an `fdiv.s` by zero and a `csrwi frm, 3`. Under
`--single-cycle`, `--hazard forward` and `--hazard stall` alike it ends with
`MEM_FAULT` (`lw out of bounds at address 0x7ffffff0`), `pc = 0x00000014`
and `fcsr =0x00000000`: no DZ, frm unchanged.
`tests/programs/faults/precise_csr_fault.s` is point 2: a write to the
nonexistent CSR 0xc00 followed by an `fadd.s`; it ends in
`ILLEGAL_INSTRUCTION` at `pc = 0x0000000c` with fcsr 0 in all three models.

One consequence to know: when a run is stopped by `--max-cycles`, not by an
exit or a fault, it stops mid-pipeline, and fcsr may already hold the flags
of an instruction that has passed EX but not yet written back. A program
whose first instruction is `fdiv.s ft0, ft1, ft2` (0 / 0, since every
register starts at 0), stopped with `--max-cycles 4`, shows
`fcsr =0x00000010` (NV) while `ft0` is still 0 and `retired` is 0; the
single-cycle model stopped after 1 cycle has `ft0 = 0x7fc00000` and the
same fcsr. No test in this repository compares the state of a run that
ended at the cycle limit.

### 4.5 The evidence

* `tests/check_fp.py` runs a quarter of its vectors on the pipeline with
  both hazard units: 190000 results each, 0 wrong.
* `tests/run_tests.py` requires every program in `tests/programs/` to end
  in the same registers, fcsr, pc and status in the pipeline (stall and
  forward units, every predictor) as in the single-cycle model.
* `tests/fuzz.py` generates programs that mix integer, M and F
  instructions, CSR accesses and changes of the rounding mode (a few end
  in an invalid dynamic rounding mode or an out-of-bounds access on
  purpose): `make fuzz` (500 programs, seed 1) reported
  `500/500 random programs agree in all 13 configurations (seed 1)`.
* The course's lab 5 sample tests (`tests/reference/lab5_fp/`) are
  reproduced byte for byte, including fcsr and the stall-unit runs
  (`evaluation.md`).
