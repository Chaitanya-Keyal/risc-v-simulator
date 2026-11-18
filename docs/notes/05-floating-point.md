# Floating point - RV32F and the FP operations unit

## In short

The F extension adds 32 floating-point registers (`f0`-`f31`, IEEE 754 single
precision, stored as raw bits) and `fcsr`, which holds the dynamic rounding
mode `frm` and five sticky exception flags. `isa/rv32f.c` implements all 26
instructions (plus two old aliases). Arithmetic runs on the host FPU, which is
already IEEE compliant: set the host rounding mode, do the operation in
`float`, read the host's exception flags back, replace any NaN result with the
canonical NaN `0x7fc00000`. The one rounding mode C cannot select (round to
nearest, ties to max magnitude) is derived by detecting exact ties. The
pipeline needs nothing new for FP (lab sheet 5): the registry says which
operands are f registers, so the hazard unit and forwarding treat them like
x registers, and every EX unit, FP and M included, takes 1 cycle. `fcsr` is
read and written in EX, in program order (FP flags are ORed in there, the
CSR instructions run there), so it needs no forwarding and no stall; a
fault (or the exit `ecall`) restores it. `--latency hp`, an extension beyond the sheet, gives
Hennessy & Patterson's multi-cycle units: an FP adder (4 cycles,
pipelined), a multiplier shared with integer multiply (7, pipelined) and a
divider/square-root unit shared with integer divide (25, not pipelined).
Different latencies bring out-of-order completion, so the hazard unit also
handles structural and WAW hazards.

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
| CSR | `frcsr`, `fscsr`, `frrm`, `fsrm`, `frflags`, `fsflags` (+ immediate forms), all `csrr*` on `fflags`/`frm`/`fcsr` | int (runs in EX) |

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

Flags are sticky: each instruction ORs its `fflags` into `fcsr` in EX
(`exec_execute()` in `core/exec.c`), and only a CSR write clears them. The
course's reference `ui/` prints no f registers, so the batch dump has none;
`--fregs` prints them after it (`print_f_registers()` in `app/console.c`),
with `fcsr` decoded as in the reference implementation's lab 5 goldens (lab
sheet 5's line, with two spaces before `(` and before `flags`), flags in
the order NV DZ OF UF NX, `none` when clear:

```
fcsr =0x00000001  (frm=0  flags: NX)       (tests/t1_fp_arith.s --batch --fregs)
fcsr =0x0000000a  (frm=0  flags: DZ UF)    (tests/programs/fp/flags_accrual.s --batch --fregs)
```

### fcsr in the pipeline: EX, in program order

`fcsr` is written by almost every FP instruction and read by `frflags`,
`frcsr` and every FP instruction with the `dyn` rounding mode, yet it is
not among the registers the hazard unit compares. It needs no hazard logic
for one structural reason (lab sheet 5): it is read and written only in EX,
and instructions go through EX one at a time, in program order. Branches
resolve in EX too, so no misprediction squashes an instruction that has
reached EX. Each instruction sees the flags of every older one and none of
a younger one: nothing to forward, nothing to stall for.

| State | Written in | Read in | So |
|-------|------------|---------|----|
| f registers | WB | ID, or forwarded into EX | forwarding and the load-use stall, exactly as for x registers |
| `fflags` | EX (flags of `compute`, CSR writes) | EX (CSR reads) | nothing |
| `frm` | EX (`fsrm`, `csrw frm`) | ID (`dyn` instructions resolve their mode) | nothing: EX runs before ID within a cycle, so an older `fsrm` has always written `frm` first |

So the CSR instructions are ordinary instructions: their registry entry has
a `csr` function (`CsrFn`, `isa/zicsr.c`) that runs in EX with the
forwarded `rs1`, and the old value goes to `rd` in WB, forwarded like any
result. Nothing waits for them to commit; only `ecall`/`ebreak` still
serialize. Even with `--latency hp` an `frflags` right behind a 25-cycle
`fdiv.s` does not wait: the divide's result and flags are computed when it
enters the divider (the result is only held back), so its flags are in
`fcsr` from then on. `instret` read in EX adds the older instructions still
in flight, so it is the single-cycle value.

One addition to the sheet here: faults. "Never squashed after EX" holds for
branches, not for an older instruction that faults later (a load finds its
bad address in MEM, by which time the instruction behind it has run EX).
When a fault reaches WB, `rollback_fcsr()` (`pipeline/pipeline_stages.c`)
restores the `fcsr` that the oldest younger instruction found in EX
(`PipeSlot.fcsr_before`): that undoes every younger change and keeps every
older one. Then the younger ones are squashed, so the fault stays precise.
`tests/programs/errors/fcsr_rollback.s` faults a load with an `fdiv.s` by
zero and a `csrwi frm, 3` behind it, and `fcsr` must end as in the
single-cycle model, all zero (`fcsr_rollback_slow_int.s`: the same with a
4-cycle integer unit).

The exit `ecall` is the same case: it ends the program in WB, and the
instructions behind it never run, but one may already have been through EX
and raised a flag. So `stage_wb()` calls `rollback_fcsr()` whenever WB
stops the CPU (exit, `ebreak` or a fault), not only for a fault.
`tests/programs/fp/flags_after_exit.s` has an `fdiv.s` by zero right after
the exit `ecall`: `fcsr` must end with no flag, as in the single-cycle model.

If `fcsr` were written in WB instead (this simulator's design before lab
sheet 5: flags ORed at commit, CSR instructions serializing), an `frflags`
in EX could miss the flags of the two older instructions in MEM and WB. It
would have to stall until they had written back, or their flags would have
to be forwarded (ORed in from EX/MEM and MEM/WB) like a register value; and
an `fsrm` would have to hold back every younger FP instruction until it
committed, since they read `frm` in ID. In return, a squashed or faulting
instruction could never have touched `fcsr`, so no rollback.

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
the pipeline in ID. `frm` only changes in a CSR instruction, which runs in
EX, and an older one has always been through EX by then (EX runs before ID
within a cycle), so the value read in ID is the right one.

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

Lab sheet 5 adds nothing to the pipeline. A program that uses FP runs on
the same pipeline as any other: plain `--batch` is `forward`, `2bit`, and
`--hazard stall` or `--hazard forward` only change the hazard unit (still
`2bit`). The operand classes in the
registry entry (`FFF`, `XF_`, ...) tell ID which file to read, the hazard
unit and forwarding which register file a number belongs to (`slot_writes`
compares both), and WB which file to write. With the default 1-cycle units
FP code runs exactly like integer code: a dependent FP instruction takes its
operand from EX/MEM or MEM/WB, and with forwarding the only stall left is
load-use (`flw` then a use of the loaded register: 1 stall, then MEM/WB).

Lab sheet 5's four programs (`tests/t1_fp_arith.s` ... `t4_fp_program.s`,
rebuilt from the sheet) give its instruction counts and final state, but
not all of its timing table, since the timing now follows the reference
implementation's sample tests (`tests/reference/lab5_fp/`, which match
exactly): `ecall` reads `a7` and `a0` through the hazard unit (so they
are forwarded to it, or it stalls for them), and the `stall` unit waits for a producer in EX or MEM
only, not WB (2 stall cycles back to back, not the sheet's 3):

| Program | retired | `forward`: cycles, stalls, forwards | `stall`: cycles, stalls | sheet: forward / stall |
|---------|---------|------------------|---------------|-----------|
| t1_fp_arith | 36 | 41, 1, 12 | 52, 12 | 41, 1, 11 / 56, 16 |
| t2_conversions | 109 | 113, 0, 48 | 144, 31 | 113, 0, 47 / 167, 54 |
| t3_special_values | 72 | 76, 0, 8 | 83, 7 | 76, 0, 7 / 85, 9 |
| t4_fp_program | 133 | 159, 14, 65 | 228, 83 | 159, 14, 61 / 261, 116 |

| Unit | FP instructions | Integer instructions | Latency (default / `--latency hp`) | Pipelined |
|------|-----------------|----------------------|---------|-----------|
| `fpadd` | add, sub, min, max, compares, conversions | - | 1 / 4 | yes |
| `mul` | `fmul`, fused multiply-add | `mul*` | 1 / 7 | yes |
| `div` | `fdiv`, `fsqrt` | `div*`, `rem*` | 1 / 25 | no |
| `int` | `flw`/`fsw` (address), moves, sign injection, `fclass` | everything else, CSR instructions | 1 / 1 | yes |

`--latency hp` (Hennessy & Patterson, beyond the sheet) adds, through the
same hazard unit (details in 02-pipeline.md and 03-hazards-forwarding.md):

* **RAW on a unit result:** a consumer waits in ID until the producer
  reaches EX/MEM, then gets the value by forwarding.
* **Structural:** one instruction may leave EX per cycle, and the divider
  takes one instruction at a time.
* **WAW:** `fdiv.s f1` then `fadd.s f1`: the `fadd` waits so it finishes after
  the `fdiv`, and the final `f1` is the `fadd`'s value.
* **Still nothing for `fcsr`:** it changes in EX, which instructions enter in
  program order, so the order they finish in does not matter.

From `docs/examples/waw_structural.s` (`--batch --latency hp --trace`; 0x10
is the first `fdiv.s`, 0x14 the `fadd.s`, 0x18 the second `fdiv.s`, 0x1c and
0x20 the `fmul.s`; EX shows the oldest instruction in a unit when ID/EX is
empty):

```
[cycle    10] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB ----------
[cycle    32] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM ---------- | WB ----------
[cycle    37] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM ---------- | WB 0x00000014
```

The trace line only shows addresses; why ID waits, and what is in each
unit, is in the debugger's `step` (`./rvsim docs/examples/waw_structural.s
--latency hp`, then `step 31`, `step`). In cycle 10 the `fadd.s` waits with
`stall: waw`; in cycle 32 the second `fdiv.s`:

```
pipeline after cycle 32 (stage: instruction it held)
  IF   0x0000001c  fmul.s ft4, ft0, ft1             stall
  ID   0x00000018  fdiv.s ft3, ft0, ft0             stall: structural
  EX   0x00000014  fadd.s ft2, ft0, ft1
  MEM  -
  WB   -
  in div   unit: 0x00000010  fdiv.s ft2, ft0, ft1  (finishes EX in cycle 34)
  in fpadd unit: 0x00000014  fadd.s ft2, ft0, ft1  (finishes EX in cycle 35)
```

It takes 62 cycles that way, 15 without `--latency hp` (no stall at all).
`--latency fpadd=2,mul=3,div=10` (1-32 each) sets single units; the test
suite also runs every program with `--latency hp` and with
`fpadd=2,mul=3,div=5` to make sure the results never depend on timing.

## Demo

```bash
./rvsim tests/programs/fp/special_values.s --batch --single-cycle --fregs | sed -n '/fp registers/,$p'
./rvsim tests/programs/fp/rounding_static.s --batch --single-cycle --fregs | tail -4
./rvsim tests/programs/syscalls/print_float.s --batch | head -12   # RARS-style printing
./rvsim tests/programs/errors/fcsr_rollback.s --batch --fregs | grep -E 'status|fcsr'   # DZ undone by the fault
./rvsim tests/programs/fp/flags_after_exit.s --batch --fregs | grep -E 'status|fcsr'  # DZ behind the exit undone
./rvsim docs/examples/waw_structural.s --batch --latency hp --diagram   # the H&P FP units at work
./rvsim tests/programs/hazards/long_latency.s --batch --latency hp | grep CPI   # 7.143; 1.095 by default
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
* **When are WAW checks needed?** Only with multi-cycle units
  (`--latency`). By default (lab sheet 5) every unit takes 1 cycle, so
  instructions finish EX in order and the check never fires. With
  `--latency hp` FP latencies differ, so a later instruction can finish
  first.
* **Why does `fcsr` need no forwarding and no stall, when the f registers
  do?** `fcsr` is read and written in EX, in program order, and branches
  resolve in EX, so whatever reaches EX is on the right path: each
  instruction sees exactly the flags of the older ones. The f registers are
  written in WB, three stages after a value is computed, so a younger reader
  needs forwarding (or a stall). Same machine, two pieces of state; the
  difference is only which stage writes. Written in WB, `fcsr` would need
  `frflags` to stall (or flags forwarded from EX/MEM and MEM/WB) and `fsrm`
  to hold back younger FP instructions.
* **What if an older instruction faults after a younger one changed
  `fcsr`?** `rollback_fcsr()` restores the `fcsr` the oldest younger
  instruction found in EX before the younger ones are squashed, so the fault
  is precise (`tests/programs/errors/fcsr_rollback*.s`). The exit `ecall`
  does the same for the instructions behind it
  (`tests/programs/fp/flags_after_exit.s`). That is an addition to the
  sheet, whose argument only covers branches.
* **FP added a second register file, a third source and a status register.
  Why did the pipeline not need changing?** (1) Operand metadata lives in
  the registry entry (`rd_class` ... `rs3_class`, `has_rm`, `match_rs2`),
  not in pipeline code, so an entry like `fadd.s`'s `FFF` is all it takes.
  (2) Registers carry their file: the hazard unit and forwarding compare
  (`RegClass`, number) pairs (`slot_writes`), the counterpart of the sheet's
  unified numbers 0-63, so `t0` and `ft0` never match and FP dependences
  are seen like integer ones. (3) `flw`/`fsw` are ordinary loads and stores
  (`.mem = MEM_LOAD`/`MEM_STORE`) through MEM; only the register file
  differs. The thing added in advance: the third source, `rs3`/`src3`,
  read in ID and forwarded in EX, for the fused multiply-adds.
* **What does `fcvt.w.s` give for 2.5, -2.5 and 3.5?** rne / rtz / rdn / rup
  / rmm: 2.5 gives 2, 2, 2, 3, 3; -2.5 gives -2, -2, -3, -2, -3; 3.5 gives
  4, 3, 3, 4, 4 (all with NX). 2.5 and 3.5 are both ties, and rne picks the
  even neighbour: 2 for 2.5, 4 for 3.5. Rounding half away from zero would
  give 3 and 4, and only 2.5 would show the bug.
* **Why does min_subnormal * 1.0 raise nothing, but FLT_MIN * FLT_MIN UF and
  NX?** UF means tiny *and* inexact. 1.4E-45 * 1.0 is subnormal but exact,
  so no flag. FLT_MIN squared (2^-252) is far below the smallest subnormal,
  rounds to +0, and is inexact: UF and NX. Hence OF and UF always come with
  NX.
* **Why does `fneg.s` of a signalling NaN keep it and raise nothing, while
  `fadd.s` gives `0x7fc00000` and NV?** `fneg.s` is `fsgnjn.s fd, fs, fs`, a
  bit operation on the sign: `0x7fa00000` becomes `0xffa00000`, payload and
  all, no flag. `fadd.s` is arithmetic: a signalling NaN operand is invalid
  (NV), and every NaN arithmetic produces is the canonical NaN.
* **What does `-frounding-math` do?** It tells GCC that the rounding mode
  can change at run time, so it must not evaluate FP expressions at compile
  time or assume round-to-nearest.

## Likely code changes

| Change | Where |
|--------|-------|
| a new FP instruction | a row in `rv32f[]` in `isa/rv32f.c` with a compute function, operand classes (`FFF`, `XF_`, ...), `has_rm` and `unit` |
| a separate FP multiplier (not shared with `mul`) | a new `FuncUnit` in `core/isa_registry.h`, a row in `functional_units_default()` (and `functional_units_hp()`), `.unit` in the `fmul`/`fmadd` rows |
| pipelined divider | `pipelined = true` for `div` in `functional_units_default()` |
| different latencies | `functional_units_default()` (1 each, the sheet's), `functional_units_hp()` (`--latency hp`), or `--latency U=N` |
| `fcsr` written in WB instead of EX | OR the flags in `exec_commit()` instead of `exec_execute()`; give the CSR instructions an `execute` function (serializing) again, or stall a CSR access while an older FP instruction is in flight; `rollback_fcsr()` is then unnecessary |
| the `fcsr` line | `print_f_registers()` in `app/console.c` (`--fregs` after a batch run, and the debugger's `fregs`); not `ui/`, which the evaluator replaces |
| default rounding mode when the operand is omitted | `fields()` in `assembler/asm_instr.c` (`RM_DYN`) |
| print FP registers as floats only | `print_f_registers()` in `app/console.c` (the decoded values are printed only for `fregs`, its `values` argument) |
| D extension | 64-bit FP registers, NaN-boxing for single values, a new `isa/rv32d.c` |
