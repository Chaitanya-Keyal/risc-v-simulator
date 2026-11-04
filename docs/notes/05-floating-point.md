# Floating point - RV32F and the FP operations unit

## In short

The F extension adds 32 floating-point registers (`f0`-`f31`, IEEE 754 single
precision, stored as raw bits) and `fcsr`, which holds the dynamic rounding
mode `frm` and five sticky exception flags. `isa/rv32f.c` implements all 26
instructions (plus two old aliases). Arithmetic runs on the host FPU, which is
already IEEE compliant: set the host rounding mode, do the operation in
`float`, read the host's exception flags back, replace any NaN result with the
canonical NaN `0x7fc00000`. The one rounding mode C cannot select (round to
nearest, ties to max magnitude) is derived by detecting exact ties. In the
pipeline, FP instructions run in three extra functional units after
Hennessy & Patterson: an FP adder (4 cycles, pipelined), a multiplier shared
with integer multiply (7, pipelined) and a divider/square-root unit shared with
integer divide (25, not pipelined). Different latencies bring out-of-order
completion, so the hazard unit also handles structural and WAW hazards.

## IEEE 754 single precision

```
  31  30      23  22                    0
 +---+----------+------------------------+
 | s | exponent |        fraction        |    value = (-1)^s * 1.fraction * 2^(exponent - 127)
 +---+----------+------------------------+
```

| Exponent | Fraction | Class | Example |
|----------|----------|-------|---------|
| 1-254 | any | normal | `0x3fc00000` = 1.5 |
| 0 | 0 | +0 / -0 | `0x80000000` = -0.0 |
| 0 | not 0 | subnormal (no hidden 1) | `0x00000001` = 1.4E-45 |
| 255 | 0 | +inf / -inf | `0x7f800000` |
| 255 | top bit 1 | quiet NaN | `0x7fc00000` (canonical) |
| 255 | top bit 0, rest not 0 | signalling NaN | `0x7f800001` |

## The instructions

| Group | Instructions | Unit |
|-------|--------------|------|
| load/store | `flw`, `fsw` | int |
| arithmetic | `fadd.s`, `fsub.s` / `fmul.s` / `fdiv.s`, `fsqrt.s` | fpadd / mul / div |
| fused multiply-add | `fmadd.s` (a*b+c), `fmsub.s` (a*b-c), `fnmsub.s` (-a*b+c), `fnmadd.s` (-a*b-c) | mul |
| sign injection | `fsgnj.s`, `fsgnjn.s`, `fsgnjx.s` (pseudos `fmv.s`, `fneg.s`, `fabs.s`) | int |
| min/max | `fmin.s`, `fmax.s` | fpadd |
| compare (result in an integer register) | `feq.s`, `flt.s`, `fle.s` | fpadd |
| classify | `fclass.s` | int |
| convert | `fcvt.w.s`, `fcvt.wu.s` (float to int), `fcvt.s.w`, `fcvt.s.wu` (int to float) | fpadd |
| move bits | `fmv.x.w`, `fmv.w.x` (old names `fmv.x.s`, `fmv.s.x`) | int |
| CSR | `frcsr`, `fscsr`, `frrm`, `fsrm`, `frflags`, `fsflags` (+ immediate forms), all `csrr*` on `fflags`/`frm`/`fcsr` | serializing |

The registry table in `rv32f.c` gives each entry its operand register files
(for example `XF_` = integer rd, FP rs1 for `fcvt.w.s`), so the decoder,
assembler, disassembler and hazard unit all know which file each register
number refers to.

## fcsr

```
 7   5 4  3  2  1  0
+-----+--+--+--+--+--+
| frm |NV|DZ|OF|UF|NX|     fcsr = frm << 5 | fflags
+-----+--+--+--+--+--+
```

| Flag | Raised by |
|------|-----------|
| NV invalid | 0/0, inf - inf, sqrt(-1), inf * 0, any signalling NaN input, an out-of-range or NaN conversion, `flt`/`fle` with a NaN |
| DZ divide by zero | x/0 for finite non-zero x |
| OF overflow | a rounded result too large |
| UF underflow | a tiny and inexact result (tininess detected after rounding) |
| NX inexact | the result had to be rounded |

Flags are sticky: each instruction ORs its `fflags` into `fcsr` when it
commits (`exec_commit`), and only a CSR write clears them. Squashed
instructions never commit, so they never set a flag.

## Rounding modes

| rm | Name | Rounds |
|----|------|--------|
| 0 | `rne` | to nearest, ties to even |
| 1 | `rtz` | towards zero |
| 2 | `rdn` | down (towards -inf) |
| 3 | `rup` | up (towards +inf) |
| 4 | `rmm` | to nearest, ties away from zero |
| 7 | `dyn` | use `frm` (the default when the operand is left out) |

5 and 6 are reserved: an instruction with such a mode, or with `dyn` while
`frm` holds 5-7, is an illegal instruction. `exec_rounding_mode()`
(`core/exec.c`) resolves the mode; the single-cycle model does it at decode,
the pipeline in ID (as `frm` only changes in a serializing CSR instruction,
the value read in ID is the right one).

## How arithmetic is computed

`fp_arith()` in `rv32f.c`, for `fadd`, `fsub`, `fmul`, `fdiv`, `fsqrt` and the
four fused operations:

1. `feclearexcept(FE_ALL_EXCEPT)` and `fesetround()` to the instruction's
   mode (`host_rounding()`).
2. The operation on host floats (`host_float_op()`): `+ - * /`, `sqrtf`, or
   `fmaf` for the fused ones, which rounds a*b+c once, not twice.
3. `fetestexcept()` mapped onto the RISC-V flags (`host_flags()`), then back
   to round-to-nearest.
4. A NaN result becomes `0x7fc00000`. The host would produce `0xffc00000` or
   pass an input NaN's payload through; RISC-V requires the canonical NaN.

Details that make this reliable:

* The operands and the result are `volatile`, and the Makefile builds with
  `-frounding-math`. Without that, the compiler could fold an operation at
  compile time (in round-to-nearest) or move it across `fesetround()`.
* Registers hold raw bits; `as_float()`/`as_bits()` convert with `memcpy`,
  not pointer casts (which would break C's aliasing rules).
* RISC-V requires the invalid flag for `inf * 0 + qNaN` in a fused
  operation, which IEEE leaves open, so `fp_arith()` sets it explicitly.
* The negated fused forms flip sign bits of the inputs (`fnmsub` = fma(-a, b,
  c)), which raises no flag, like IEEE negation.

### RMM: ties away from zero

C has no RMM rounding mode. RMM gives the same result as RNE except when the
exact result is exactly halfway between two floats: RNE then picks the one
with an even last bit, RMM the one further from zero. `round_ties_away()`
computes the operation again in `double` (`host_double_op()`) and checks
whether that double is exactly the midpoint between RNE's result and its
neighbour. A halfway value needs only 25 significant bits, so whenever it is
a tie the double result is exact; if the double operation was inexact, it
cannot be a tie and RNE's answer stands. Division and square root never
produce ties. Conversions use `round()` (ties away) for float to int, and
the same tie check for int to float.

```
1.0 + 2^-24 (exactly halfway between 1.0 and 1.0000001)
  rne -> 1.0 (0x3f800000)    rmm -> 1.0000001 (0x3f800001)    flags NX
```

## The other instructions

| Instruction | Rule |
|-------------|------|
| `fsgnj/fsgnjn/fsgnjx` | pure bit operations on the sign: no flags, NaNs pass through unchanged |
| `fmin/fmax` | IEEE 754-2019 minimumNumber/maximumNumber: a NaN operand is ignored, two NaNs give the canonical NaN, -0 counts as less than +0, a signalling NaN raises NV |
| `feq` | quiet: NV only for a signalling NaN; any NaN compares false |
| `flt`, `fle` | signalling: NV for any NaN; false |
| `fclass` | one bit of ten: -inf, -normal, -subnormal, -0, +0, +subnormal, +normal, +inf, sNaN, qNaN (bits 0-9) |
| `fcvt.w[u].s` | round to an integer with rm (exact in `double`), then saturate: too large or +inf gives the maximum, too small or -inf the minimum (0 for unsigned), NaN the maximum; all of those raise NV only; otherwise NX if rounding changed the value |
| `fcvt.s.w[u]` | the integer is exact as a `double`; converting that to float under rm is one correct rounding (NX for large integers) |
| `fmv.x.w`, `fmv.w.x` | copy the 32 bits between register files, no conversion |

Checked edge cases (each one run on the simulator):

| Operation | Result | Flags |
|-----------|--------|-------|
| 0 / 0 | `0x7fc00000` (canonical NaN) | NV |
| 1 / 0 | `0x7f800000` (+inf) | DZ |
| sqrt(-1) | `0x7fc00000` | NV |
| inf - inf | `0x7fc00000` | NV |
| `fcvt.w.s` NaN | `0x7fffffff` | NV |
| `fcvt.w.s` -inf | `0x80000000` | NV |
| `fcvt.wu.s` -1.0 | 0 | NV |
| `fcvt.wu.s` -0.3, rtz | 0 | NX |
| `fcvt.w.s` 2.5 under rne / rmm / rdn | 2 / 3 / 2 | NX |
| `fmin` +0, -0 | -0 | - |
| `fmax` qNaN, 1.0 | 1.0 | - |
| `fmin` qNaN, qNaN | `0x7fc00000` | - |
| `feq` qNaN, 1.0 | 0 | - |
| `flt` qNaN, 1.0 | 0 | NV |
| `feq` sNaN, 1.0 | 0 | NV |

## Where RARS 1.6 differs from the spec

The tests follow the spec; these files are marked `@rars no` (see
`tests/programs/README.md`):

| Case | RARS 1.6 | Spec (and this simulator) |
|------|----------|---------------------------|
| `fcvt.w.s` of 2.5 under rne | 3 (ties away) | 2 (ties to even) |
| `flt`/`fle` with an infinite operand | wrong, e.g. `flt(-inf, inf) = 0` | IEEE ordering |
| invalid `fcvt.wu.s` of a fractional negative | NV and NX | NV only |
| `fmadd(inf, 0, qNaN)` | no flag | NV |
| exact zero result under rdn in a fused op | +0 | -0 |
| tininess (underflow flag) | before rounding | after rounding |

RARS also NaN-boxes its 64-bit FP registers, so an FP register never written
reads as NaN there; here registers start at +0.0.

## The FP unit in the pipeline

| Unit | FP instructions | Integer instructions | Latency | Pipelined |
|------|-----------------|----------------------|---------|-----------|
| `fpadd` | add, sub, min, max, compares, conversions | - | 4 | yes |
| `mul` | `fmul`, fused multiply-add | `mul*` | 7 | yes |
| `div` | `fdiv`, `fsqrt` | `div*`, `rem*` | 25 | no |
| `int` | `flw`/`fsw` (address), moves, sign injection, `fclass` | everything else | 1 | yes |

What this adds to the pipeline (details in 02-pipeline.md and
03-hazards-forwarding.md):

* **RAW on a unit result:** a consumer waits in ID until the producer
  reaches EX/MEM, then gets the value by forwarding.
* **Structural:** one instruction may leave EX per cycle, and the divider
  takes one instruction at a time.
* **WAW:** `fdiv.s f1` then `fadd.s f1`: the `fadd` waits so it finishes after
  the `fdiv`, and the final `f1` is the `fadd`'s value.
* **Precise flags:** `fflags` is ORed in at commit, so the order instructions
  finish in does not matter, and squashed instructions add nothing.
* **CSR access serializes:** `fsrm`, `fsflags` and friends wait for every
  older FP instruction to finish, so a flag read sees all of them, and a new
  rounding mode applies exactly from the next instruction on.

From `docs/examples/waw_structural.s` (`--batch --trace`; 0x10 is the first
`fdiv.s`, 0x14 the `fadd.s`, 0x18 the second `fdiv.s`, 0x1c and 0x20 the
`fmul.s`):

```
[cycle 10] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB ----------   IF stall, ID stall: waw   units: fdiv.s
[cycle 32] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM ---------- | WB ----------   IF stall, ID stall: structural   units: fdiv.s, fadd.s
[cycle 37] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM ---------- | WB 0x00000014   units: fdiv.s, fmul.s, fmul.s
```

`--latency fpadd=2,mul=3,div=10` (1-32 each) changes the units; the test
suite also runs every program with `fpadd=1,mul=1,div=1` and
`fpadd=2,mul=3,div=5` to make sure the results never depend on timing.

## Demo

```bash
./rvsim tests/programs/fp/special_values.s --batch --single-cycle | sed -n '/fp registers/,$p'
./rvsim tests/programs/fp/rounding_static.s --batch --single-cycle | tail -4
./rvsim tests/programs/syscalls/print_float.s --batch | head -12   # RARS-style printing
./rvsim docs/examples/waw_structural.s --batch --diagram          # the FP units at work
./rvsim tests/programs/hazards/long_latency.s --batch --latency div=5 | grep CPI   # 2.452, 7.143 with div 25
```

## Likely viva questions

* **Why store FP registers as `uint32_t`?** `fmv`, `fsgnj`, `flw`/`fsw` must
  move bits unchanged (NaN payloads included), and the register dump shows
  bits. Arithmetic converts with `memcpy` when it needs a float.
* **What is the canonical NaN and why replace results with it?** `0x7fc00000`.
  RISC-V requires every arithmetic NaN result to be this one value, so
  results do not depend on the host's NaN rules.
* **Why can't `fmadd` be computed as `a*b + c`?** That rounds twice: once
  after the multiply and once after the add. A fused multiply-add rounds
  once, and the results can differ in the last bit.
* **What happens on `fcvt.w.s` of 3e9?** Out of range: the result saturates
  to `0x7fffffff` and NV is set.
* **Why is `fmin(+0, -0) = -0`?** IEEE 754-2019 orders -0 below +0 for
  min/max, although they compare equal.
* **How is RMM done without a host mode?** Compute with RNE; if the result
  was inexact, recompute in double, and if the exact value is exactly the
  midpoint between RNE's answer and its neighbour, take the neighbour
  further from zero.
* **Why do FP instructions need WAW checks but integer ones do not?** All
  integer ALU instructions take 1 cycle and finish in order. FP latencies
  differ, so a later instruction can finish first.
* **What does `-frounding-math` do?** It tells GCC that the rounding mode
  can change at run time, so it must not evaluate FP expressions at compile
  time or assume round-to-nearest.

## Likely code changes

| Change | Where |
|--------|-------|
| a new FP instruction | a row in `rv32f[]` in `isa/rv32f.c` with a compute function, operand classes (`FFF`, `XF_`, ...), `has_rm` and `unit` |
| a separate FP multiplier (not shared with `mul`) | a new `FuncUnit` in `core/isa_registry.h`, a row in `functional_units_default()`, `.unit` in the `fmul`/`fmadd` rows |
| pipelined divider | `pipelined = true` for `div` in `functional_units_default()` |
| different latencies | `functional_units_default()`, or `--latency` |
| default rounding mode when the operand is omitted | `fields()` in `assembler/asm_instr.c` (`RM_DYN`) |
| print FP registers as floats only | `print_fp_registers()` in `ui/cli_display.c` |
| D extension | 64-bit FP registers, NaN-boxing for single values, a new `isa/rv32d.c` |
