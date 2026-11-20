# 03. Data hazards and the hazard units

An instruction reads its registers in ID, but its producer writes them
only in WB, three stages later. A consumer one or two instructions behind
its producer would read an old value. Once per cycle, before any stage
runs, the pipeline describes each stage to a pluggable hazard unit (only
control signals, never data) and applies its two answers: hold the
instruction in ID for a cycle (a stall), and, for each operand of the
instruction in EX, take a newer value from the EX/MEM or MEM/WB latch (a
forward). Register numbers are unified (x1-x31 are 1-31, f0-f31 are
32-63, x0 is "none"), so integer and floating-point registers go through
the same comparisons. Three units exist: `none` (deliberately wrong),
`stall` (wait until the producer has written back: 2 cycles at distance
1, 1 at distance 2) and `forward` (the default: forward from EX/MEM and
MEM/WB, stall 1 cycle only when a loaded value is used right away). Every
number below comes from the programs in `tests/programs/timing/`, whose
comments derive each counter by hand.

## Where the code is

| File | What | Written by |
|---|---|---|
| `pipeline/hazard.h` | `HazardSlot`, `HazardInput`, `ForwardSel`, `HazardDecision`, `HazardDetector` | course |
| `pipeline/hazard.c` | `hazard_find()`: the table of units | course |
| `pipeline/hazard_none.c` | `decide_none()` | course |
| `pipeline/hazard_stall.c` | `decide_stall()` | ours |
| `pipeline/hazard_forward.c` | `decide_forward()`, `forward_source()` | ours |
| `pipeline/control.h`, `pipeline/control.c` | `Control`, unified register numbers; `control_from_instr()` | course; the function is ours |
| `pipeline/pipeline.c` | `peek_id_slot()`, `slot_of()`; `forward_mux()` and the stall handling in `stage_id()`/`stage_if()` | course; the last three are ours |

## 1. Which hazards exist here

Only read-after-write (RAW) hazards on registers. The pipeline is in
order and single-issue, every instruction takes one cycle per stage, and
registers are written only in WB, in program order, so a later write can
never overtake an earlier one (no WAW) and a write can never happen
before an earlier read (no WAR). Memory is accessed only in MEM, in
program order, so there are no memory hazards either. `fcsr` is read and
written in EX, in order (note 02), so it needs no hazard logic.

Say a producer is at distance d from its consumer (d = 1: right ahead).
When the consumer is in EX:

| d | producer is in | its value is |
|---|---|---|
| 1 | MEM | in the EX/MEM latch (`alu_result`), unless it is a load: a load's value appears only at the end of MEM |
| 2 | WB | in the MEM/WB latch (`wb_val`), also for a load |
| 3 or more | retired | in the register file: when the consumer was in ID, the producer was in WB, and WB writes before ID reads |

## 2. The plug-in interface

```c
/* What one stage holds this cycle, as far as the hazard unit can see. */
typedef struct {
    int     valid;   /* 0 = bubble (ctrl is then meaningless) */
    Control ctrl;
} HazardSlot;

typedef struct {
    HazardSlot id;   /* in ID this cycle: will read the register file    */
    HazardSlot ex;   /* in EX this cycle (the ID/EX latch)                */
    HazardSlot mem;  /* in MEM this cycle (EX/MEM): result = alu_result   */
    HazardSlot wb;   /* in WB this cycle (MEM/WB): result = loaded/ALU value */
} HazardInput;

typedef enum {
    FWD_NONE = 0,    /* use the value read from the register file in ID */
    FWD_EX_MEM,      /* use the EX/MEM latch's ALU result (instruction now in MEM) */
    FWD_MEM_WB       /* use the MEM/WB latch's write-back value (instruction now in WB) */
} ForwardSel;

typedef struct {
    int        stall;   /* hold IF and ID this cycle, bubble into EX */
    ForwardSel fwd1;    /* for the EX instruction's src1 */
    ForwardSel fwd2;    /* for the EX instruction's src2 */
    ForwardSel fwd3;    /* for the EX instruction's src3 (Lab 5: fused multiply-add) */
} HazardDecision;
```

A unit is a `HazardDetector`: a name, a description and
`decide(const HazardInput *in, HazardDecision *out)`, with `*out`
zeroed before the call (no stall, no forwarding). `hazard_find()` picks
it by the name given to `--hazard`.

**When it is consulted**: once per cycle, at the top of
`pipeline_step()`, before any stage runs, on the start-of-cycle snapshot
`cur` (note 02). The four slots are:

* `ex`, `mem`, `wb`: from the ID/EX, EX/MEM and MEM/WB latches through
  `slot_of()`, which marks a slot invalid if the latch is a bubble or
  carries a fault (a faulting instruction writes nothing, so it is
  nobody's producer).
* `id`: the instruction in IF/ID has not been decoded yet (ID decodes it
  later in this cycle), so `peek_id_slot()` decodes it now, as the ID
  stage's decoder would in hardware:

  ```c
  static HazardSlot peek_id_slot(const IF_ID_Latch *f) {
      HazardSlot s;
      memset(&s, 0, sizeof(s));
      if (!f->valid || has_fault(&f->fault)) return s;
      DecodedInstr d;
      const InstructionHandler *h;
      if (decode_instruction(f->raw, &d, &h) != DECODE_OK) return s;
      s.valid = 1;
      control_from_instr(h, &d, &s.ctrl);
      return s;
  }
  ```

  An instruction that will fault (bad fetch, unknown word) is invalid:
  it never executes, so it has no operands to wait for.

**How the answer is applied**: `hz.fwd1`-`hz.fwd3` go to `forward_mux()`
in `stage_ex()`; `hz.stall` makes `stage_id()` send a bubble into EX and
leave IF/ID alone, and `stage_if()` fetch nothing (note 02).

## 3. Unified register numbers and `control_from_instr()`

`control_from_instr()` (`pipeline/control.c`) turns a decoded
instruction into the `Control` the hazard unit compares. Each register
field becomes a unified number:

```c
static inline int reg_or_none(uint32_t r) {
    return (r == 0) ? REG_NONE : (int)r;
}

/* Operand in the x or f register file depending on the handler's flag. */
static inline int operand(uint32_t r, uint32_t flags, uint32_t fp_flag) {
    if (flags & fp_flag) return REG_FP_BASE + (int)(r & 0x1F);
    return reg_or_none(r);
}
```

* x1-x31 are 1-31; f0-f31 are 32-63 (`REG_FP_BASE` is 32). x5 and f5
  are 5 and 37, so they never match.
* **x0 is `REG_NONE`**: reading x0 depends on nobody and writing it
  produces nothing. Without this, an instruction writing x0 would be a
  "producer" and could even forward a non-zero value: `lw x0, 0(t0)`
  carries the loaded word in `wb_val`.
* **f0 is a real register** (32).

Which fields an instruction actually uses depends on its format:

| Format | src1 | src2 | src3 | dst | Also |
|---|---|---|---|---|---|
| `FMT_R` | rs1 | rs2 | | rd | |
| `FMT_R4` | rs1 | rs2 | rs3 | rd | the fused multiply-adds |
| `FMT_R2` | rs1 | | | rd | the rs2 field is part of the opcode |
| `FMT_I`, `FMT_I_SHAMT` | rs1 | | | rd | |
| `FMT_CSR` | rs1 | | | rd | `fcsr` is handled in EX |
| `FMT_I_LOAD` | rs1 | | | rd | `mem_op = MEMOP_LOAD`, width and signedness from funct3 |
| `FMT_S` | rs1 | rs2 | | | `mem_op = MEMOP_STORE`, width from funct3 |
| `FMT_B` | rs1 | rs2 | | | `is_branch` |
| `FMT_I_JALR` | rs1 | | | rd | `is_jump` |
| `FMT_J` | | | | rd | `is_jump` |
| `FMT_U`, `FMT_CSRI` | | | | rd | for `FMT_CSRI` the rs1 field is the immediate |
| `FMT_I_SYS` (`ecall`) | a7 (17) | a0 (10) | | | `is_ecall` |

Whether each field is an x or an f register comes from the handler's
flags (`IF_RD_FP` and so on, note 01): `fadd.s` is `FMT_R` with all
three flagged, `feq.s` has an x destination and f sources, `fcvt.s.w` an
f destination and an x source, `flw` an f destination and an x base,
`fsw` an x base and an f data register (src2).

Three cases matter most:

* **`ecall` reads a7 and a0.** They are not fields of the instruction,
  but its handler reads them, so `control_from_instr()` declares them:

  ```c
          case FMT_I_SYS:   /* ecall: its operands are fixed registers, not fields */
              out->src1 = REG_A7;
              out->src2 = REG_A0;
              out->is_ecall = 1;
              break;
  ```

  The hazard unit then sees an `addi a7, x0, 10` right before an
  `ecall` like any other dependency. It is also required by
  `run_handler()`, which gives the handler only the declared sources: an
  undeclared a7 would read 0 (note 02).
* **`FMT_R4` has a third source**, rs3, compared exactly like the other
  two (`fwd3`, `src3_val`).
* **CSR forms**: `csrrw`/`csrrs`/`csrrc` read rs1 (none when it is x0);
  in `csrrwi`/`csrrsi`/`csrrci` the rs1 field is a 5-bit immediate, not a
  register, so they have no source at all.

## 4. `none`: no hazard unit

```c
static void decide_none(const HazardInput *in, HazardDecision *out) {
    (void)in;
    (void)out;
}
```

Never a stall, never a forward: the pipeline runs at the ideal rate and
every consumer within distance 2 of its producer reads the stale value
from the register file. It is kept on purpose, to show what the other two
units are for (the course's first pipeline lab had no hazard handling;
this unit reproduces it). Results are wrong:

* `tests/programs/timing/distance_1.s` ends with `t1 = 1` instead of 6:
  `addi t1, t0, 1` read t0 = 0.
* `tests/programs/timing/load_use.s`: the `lw` reads its base t0 before
  `la` has written it, so it loads the word at address 0, which is the
  program's own first instruction (`t1 = 0x000002b7`), and `t2 = 1`.
* `tests/programs/timing/ecall_operands.s` does not even exit:

  ```
  $ ./rvsim tests/programs/timing/ecall_operands.s --batch --hazard none 2>&1 | grep -E 'warning|^42|^pc|^status|^  ->'
  [warning] unhandled ecall a7=0 at pc=0x00000008 (ignored)
  42
  pc = 0x00000014
  status = ILLEGAL_INSTRUCTION   cycles = 10
    -> unknown instruction 0x00000000 at pc=0x00000014 (no handler registered)
  ```

  The first `ecall` reads a7 before `addi a7, x0, 1` has written it (0:
  ignored with a warning). The second reads a7 = 1 instead of 10, so it
  prints a0 (42) instead of exiting, and the machine runs into the zero
  word after the program, which reaches WB and is raised as an illegal
  instruction: 5 retired + 5 = 10 cycles (the fault rule of note 02).

With `none`, the `forwards` and `stalls` counters are always 0, and the
counters are still exact for the (wrong) path the program takes.

## 5. `stall`: wait until the producer has written back

```c
/* Does the instruction with control signals `c` read register `reg`? */
static int reads(const Control *c, int reg) {
    return reg != REG_NONE && (c->src1 == reg || c->src2 == reg || c->src3 == reg);
}

/* Does the instruction in `producer` write a register that `c` reads? */
static int depends_on(const Control *c, const HazardSlot *producer) {
    return producer->valid && reads(c, producer->ctrl.dst);
}

static void decide_stall(const HazardInput *in, HazardDecision *out) {
    if (!in->id.valid) return;
    /* A producer in EX or MEM has not reached the register file yet. One in
     * WB has: it writes in the first half of this cycle. */
    if (depends_on(&in->id.ctrl, &in->ex) || depends_on(&in->id.ctrl, &in->mem)) {
        out->stall = 1;
    }
}
```

No forwarding: the consumer must read the register file in ID in a cycle
in which its producer is already in WB (or gone). While the producer is
in EX or MEM, the consumer is held in ID; it reads the registers again in
every cycle it spends there (note 02), and the read in the cycle its
producer is in WB already gets the new value.

* **Distance 1: 2 stalls.** Consumer in ID while the producer is in EX
  (stall), then in MEM (stall), then in WB: read, go.
* **Distance 2: 1 stall.** The producer is already in MEM when the
  consumer reaches ID: one stall, then it is in WB.
* **Distance 3: none.** The producer is in WB when the consumer is in
  ID.

**Why not 3 stalls at distance 1?** A producer in WB writes in the first
part of the cycle and ID reads after it in the same cycle (`stage_wb()`
runs before `stage_id()`), so the consumer does not have to wait for the
cycle after WB. If ID read before WB wrote, every stall would be one
cycle longer: 3, 2 and 1.

The stall unit has no special case for loads: a load is a producer like
any other, and a load's value is in the register file after its WB too.

## 6. `forward`: take the value from a latch

```c
/* Where the EX instruction's source register `src` gets its value. The
 * instruction in MEM is the newer of the two producers, so it wins. A load
 * in MEM has only its address in EX/MEM, not its value, so there is
 * nothing to forward; that case never arises, because the load-use stall
 * below holds the consumer back until the load has reached WB. */
static ForwardSel forward_source(const HazardInput *in, int src) {
    if (src == REG_NONE) return FWD_NONE;
    if (in->mem.valid && in->mem.ctrl.dst == src) {
        return in->mem.ctrl.mem_op == MEMOP_LOAD ? FWD_NONE : FWD_EX_MEM;
    }
    if (in->wb.valid && in->wb.ctrl.dst == src) return FWD_MEM_WB;
    return FWD_NONE;
}

static void decide_forward(const HazardInput *in, HazardDecision *out) {
    if (in->ex.valid) {
        out->fwd1 = forward_source(in, in->ex.ctrl.src1);
        out->fwd2 = forward_source(in, in->ex.ctrl.src2);
        out->fwd3 = forward_source(in, in->ex.ctrl.src3);
    }

    /* Load-use: the load now in EX has its value only at the end of MEM,
     * one cycle too late for an instruction that enters EX right behind it. */
    if (in->id.valid && in->ex.valid && in->ex.ctrl.mem_op == MEMOP_LOAD &&
        reads(&in->id.ctrl, in->ex.ctrl.dst)) {
        out->stall = 1;
    }
}
```

* **Forwarding works on the instruction in EX**, for each of its three
  sources. A producer at distance 1 is in MEM: `FWD_EX_MEM` takes its
  `alu_result`. At distance 2 it is in WB: `FWD_MEM_WB` takes its
  `wb_val` (the ALU result or the loaded value).
* **Newest first.** If both the instruction in MEM and the one in WB
  write the register, the one in MEM is younger, so its value is the one
  program order wants; it is checked first.
  `tests/programs/hazards/write_order.s` has two writes in a row to `fs1`
  and to `t3` with a reader right behind them.
* **A load in MEM forwards nothing.** Its EX/MEM `alu_result` is the
  address. The value exists only at the end of MEM.
* **The load-use stall.** The consumer right behind a load would be in EX
  in the same cycle as the load is in MEM, needing at the start of the
  cycle a value that exists only at its end. No forwarding path can send
  a value back in time, so the unit holds the consumer in ID for one
  cycle (the stall is decided while the load is still in EX and the
  consumer in ID). After that the load is in WB when the consumer is in
  EX, and `FWD_MEM_WB` delivers the loaded value. This is the only stall
  the forward unit ever asks for.
* **Stores.** A store's base (src1) and data (src2) are both read in ID
  and both pass through the forwarding muxes in EX, where `store_val` is
  latched. There is no forwarding into MEM, so a store of a value loaded
  by the instruction right before it gets the load-use stall like any
  other consumer (`load_then_store.s`, below).
* **`ecall`** forwards a7 and a0 like any sources (`ecall_operands.s`).
* **Floating point.** f registers are unified numbers like any other:
  `flw` followed by an `fadd.s` that uses the loaded register is a
  load-use stall (`fp_load_use.s`), and the third source of `fmadd.s` is
  checked by `reads()` and forwarded through `fwd3`
  (`fused_third_operand.s`).

## 7. A stall is not counted in a cycle with a redirect or a stop

```c
    int stall = hz.stall && !o.redirect && !o.stop && hin.id.valid;
    if (stall) p->stats.stalls++;
```

The hazard unit decides before EX runs, so it cannot know that the
branch in EX is about to redirect. If it does, the instruction it wanted
to hold in ID is on the wrong path and is squashed anyway: there is
nothing to hold and no bubble to add, so it is not a stall. The same goes
for a stop (exit or fault). Counting it would also break
`cycles = retired + 4 + stalls + 2 x redirects` (note 02).
`tests/programs/timing/stall_in_redirect_cycle.s` is that case (section
9.8).

## 8. How `forwards` is counted

`forward_mux()` adds 1 for every operand it takes from a latch, so
`fmul.s ft3, ft2, ft2` with both sources forwarded counts 2. Only
instructions that reach EX are counted, which means only correct-path
ones. `stall` and `none` never forward, so their count is 0.

The count depends on timing: a producer that would be 1 or 2 cycles ahead
can be 3 or more cycles ahead after a stall or a redirect, and then the
value comes from the register file instead. That is why `forwards`
changes with the branch predictor on the same program: on
`tests/reference/lab4_branch/b1_patterns.s` it is 375, 401, 399 and 400
under `not-taken`, `btfn`, `1bit` and `2bit` (note 04, section 8.3). It
is not graded by the evaluator.

## 9. The worked examples

To reproduce the numbers (from the repository root):

```bash
T=tests/programs/timing
G='^(status|stalls|forwards)'
./rvsim $T/distance_1.s --batch --hazard stall | grep -E "$G"   # counters
./rvsim $T/distance_1.s --batch --hazard stall --trace          # cycle by cycle
python3 tests/run_tests.py $T/                # checks every hand-derived counter
```

The last command runs every program in `tests/programs/timing/` in the
single-cycle model and the 12 pipeline configurations and compares the
counters with the `@expect-counters` lines of each program, which were
worked out by hand. It prints
`16/16 programs passed under 13 configurations each` (the count grows as
programs are added).

The diagrams are drawn from the `--trace` output (legend in note 02,
section 12: F D X M W are the stages, a repeated letter is a stall, `x`
squashed by a redirect, `-` dropped behind the exit).

### 9.1 `distance_1.s`: the result is used by the next instruction

```asm
    addi t0, x0, 5
    addi t1, t0, 1
    addi a7, x0, 10
    nop
    nop
    ecall
```

```
$ ./rvsim $T/distance_1.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 10
stalls          = 0
forwards        = 1
$ ./rvsim $T/distance_1.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 12
stalls          = 2
forwards        = 0
```

`forward`:

```
                                        1
cycle                 1 2 3 4 5 6 7 8 9 0
  000 addi t0, x0, 5  F D X M W
  004 addi t1, t0, 1    F D X M W
  008 addi a7, x0, 10     F D X M W
  00c nop                   F D X M W
  010 nop                     F D X M W
  014 ecall                     F D X M W
- 018 (past the code)             F D
- 01c (past the code)               F
```

In cycle 4 the consumer is in EX and `addi t0` in MEM: t0 comes from
EX/MEM (1 forward). 6 retired + 4 = 10 cycles.

`stall`:

```
                                        1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2
  000 addi t0, x0, 5  F D X M W
  004 addi t1, t0, 1    F D D D X M W
  008 addi a7, x0, 10     F F F D X M W
  00c nop                       F D X M W
  010 nop                         F D X M W
  014 ecall                         F D X M W
- 018 (past the code)                 F D
- 01c (past the code)                   F
```

The consumer is held in ID in cycles 3 (producer in EX) and 4 (in MEM);
in cycle 5 the producer is in WB, writes t0, and ID reads it. 2 stalls:
6 + 4 + 2 = 12 cycles. With `none` the timing is that of `forward` (10
cycles) and t1 ends as 1.

### 9.2 `distance_2.s`: used two instructions later

A `nop` between producer and consumer.

```
$ ./rvsim $T/distance_2.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 11
stalls          = 0
forwards        = 1
$ ./rvsim $T/distance_2.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 12
stalls          = 1
forwards        = 0
```

`forward`: in cycle 5 the consumer is in EX and the producer in WB: t0
comes from MEM/WB.

```
                                        1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1
  000 addi t0, x0, 5  F D X M W
  004 nop               F D X M W
  008 addi t1, t0, 1      F D X M W
  00c addi a7, x0, 10       F D X M W
  010 nop                     F D X M W
  014 nop                       F D X M W
  018 ecall                       F D X M W
- 01c (past the code)               F D
- 020 (past the code)                 F
```

`stall`: the consumer reaches ID in cycle 4, when the producer is in MEM:
one stall, and in cycle 5 it reads t0 as the producer writes it.

```
                                        1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2
  000 addi t0, x0, 5  F D X M W
  004 nop               F D X M W
  008 addi t1, t0, 1      F D D X M W
  00c addi a7, x0, 10       F F D X M W
  010 nop                       F D X M W
  014 nop                         F D X M W
  018 ecall                         F D X M W
- 01c (past the code)                 F D
- 020 (past the code)                   F
```

### 9.3 `distance_3.s`: used three instructions later

Two `nop`s between them. Every unit: 12 cycles, 0 stalls, 0 forwards.

```
$ ./rvsim $T/distance_3.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 12
stalls          = 0
forwards        = 0
```

```
                                        1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2
  000 addi t0, x0, 5  F D X M W
  004 nop               F D X M W
  008 nop                 F D X M W
  00c addi t1, t0, 1        F D X M W
  010 addi a7, x0, 10         F D X M W
  014 nop                       F D X M W
  018 nop                         F D X M W
  01c ecall                         F D X M W
- 020 (past the code)                 F D
- 024 (past the code)                   F
```

In cycle 5 the producer is in WB and the consumer in ID: WB writes, then
ID reads the new t0. This is the whole reason the stall unit never looks
at the WB slot.

### 9.4 `load_use.s`: a loaded value used right away

```asm
    la   t0, value
    lw   t1, 0(t0)
    addi t2, t1, 1
    addi a7, x0, 10
    nop
    nop
    ecall
```

(`la` is two instructions, `lui` then `addi`; `value` is a `.word 41`.)

```
$ ./rvsim $T/load_use.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 13
stalls          = 1
forwards        = 3
$ ./rvsim $T/load_use.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 18
stalls          = 6
forwards        = 0
```

`forward`:

```
                                        1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D X M W
  008 lw t1, 0(t0)        F D X M W
  00c addi t2, t1, 1        F D D X M W
  010 addi a7, x0, 10         F F D X M W
  014 nop                         F D X M W
  018 nop                           F D X M W
  01c ecall                           F D X M W
- 020 (past the code)                   F D
- 024 (past the code)                     F
```

`la`'s `addi` takes t0 from the `lui` (EX/MEM) and the `lw` takes its
base from that `addi` (EX/MEM): 2 forwards, no stall, since neither
producer is a load. In cycle 5 the `lw` is in EX and `addi t2, t1, 1` in
ID: load-use, 1 stall. In cycle 7 the consumer is in EX with the load in
WB: t1 from MEM/WB, the 3rd forward. 8 retired + 4 + 1 = 13.

`stall`: each of the three consumers follows its producer directly
(`la`'s `addi` after the `lui`, the `lw` after the `addi`, the `addi t2`
after the `lw`), so each waits 2 cycles: 6 stalls, 8 + 4 + 6 = 18.

```
                                        1 1 1 1 1 1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D D D X M W
  008 lw t1, 0(t0)        F F F D D D X M W
  00c addi t2, t1, 1            F F F D D D X M W
  010 addi a7, x0, 10                 F F F D X M W
  014 nop                                   F D X M W
  018 nop                                     F D X M W
  01c ecall                                     F D X M W
- 020 (past the code)                             F D
- 024 (past the code)                               F
```

Forwarding saves 5 of the 6 stalls; the one left is the load-use stall,
which no forwarding can remove (section 6).

### 9.5 `load_use_distance_2.s`: a loaded value used two later

As `load_use.s` with a `nop` between the `lw` and the `addi t2, t1, 1`.

```
$ ./rvsim $T/load_use_distance_2.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 13
stalls          = 0
forwards        = 3
$ ./rvsim $T/load_use_distance_2.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 18
stalls          = 5
forwards        = 0
```

`forward`: when the consumer is in EX (cycle 7) the load is in WB, so
t1 comes from MEM/WB with no stall. Forwards: `la`'s `addi`, the load's
base, t1. 9 + 4 = 13 cycles.

```
                                        1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D X M W
  008 lw t1, 0(t0)        F D X M W
  00c nop                   F D X M W
  010 addi t2, t1, 1          F D X M W
  014 addi a7, x0, 10           F D X M W
  018 nop                         F D X M W
  01c nop                           F D X M W
  020 ecall                           F D X M W
- 024 (past the code)                   F D
- 028 (past the code)                     F
```

`stall`: 2 (`la`'s `addi`) + 2 (the load's base) + 1 (t1, distance 2) =
5 stalls, 9 + 4 + 5 = 18 cycles.

```
                                        1 1 1 1 1 1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D D D X M W
  008 lw t1, 0(t0)        F F F D D D X M W
  00c nop                       F F F D X M W
  010 addi t2, t1, 1                  F D D X M W
  014 addi a7, x0, 10                   F F D X M W
  018 nop                                   F D X M W
  01c nop                                     F D X M W
  020 ecall                                     F D X M W
- 024 (past the code)                             F D
- 028 (past the code)                               F
```

### 9.6 `load_then_store.s`: storing a value just loaded

```asm
    la   t0, value
    lw   t1, 0(t0)
    sw   t1, 4(t0)
    lw   t2, 4(t0)
```

(then the usual exit sequence).

```
$ ./rvsim $T/load_then_store.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 14
stalls          = 1
forwards        = 3
$ ./rvsim $T/load_then_store.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 19
stalls          = 6
forwards        = 0
```

`forward`:

```
                                        1 1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3 4
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D X M W
  008 lw t1, 0(t0)        F D X M W
  00c sw t1, 4(t0)          F D D X M W
  010 lw t2, 4(t0)            F F D X M W
  014 addi a7, x0, 10             F D X M W
  018 nop                           F D X M W
  01c nop                             F D X M W
  020 ecall                             F D X M W
- 024 (past the code)                     F D
- 028 (past the code)                       F
```

The store's data, t1, is a source like any other: it is needed in EX,
where `store_val` is latched, so a store right behind the load is a
load-use (1 stall), and then t1 comes from MEM/WB. Its base t0 comes from
the register file: the store's second cycle in ID is cycle 6, when `la`'s
`addi` is in WB, so that second read of the registers already sees it.
Forwards: `la`'s `addi`, the first load's base, the store's data = 3.
The second `lw` (cycle 9 in MEM) reads back what the store wrote in
cycle 8 (t2 = 41). 9 + 4 + 1 = 14.

`stall`: 2 (`la`'s `addi`) + 2 (the first `lw`) + 2 (the `sw`, its
data) + 0 (the second `lw` reads only t0, written long before) = 6, so
9 + 4 + 6 = 19 cycles.

```
                                        1 1 1 1 1 1 1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D D D X M W
  008 lw t1, 0(t0)        F F F D D D X M W
  00c sw t1, 4(t0)              F F F D D D X M W
  010 lw t2, 4(t0)                    F F F D X M W
  014 addi a7, x0, 10                       F D X M W
  018 nop                                     F D X M W
  01c nop                                       F D X M W
  020 ecall                                       F D X M W
- 024 (past the code)                               F D
- 028 (past the code)                                 F
```

### 9.7 `ecall_operands.s`: a system call is a consumer

```asm
    addi a0, x0, 42
    addi a7, x0, 1
    ecall
    addi a7, x0, 10
    ecall
```

The first `ecall` has a7 at distance 1 and a0 at distance 2 (it prints
42); the second has a7 at distance 1 (it exits).

```
$ ./rvsim $T/ecall_operands.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 9
stalls          = 0
forwards        = 3
$ ./rvsim $T/ecall_operands.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 13
stalls          = 4
forwards        = 0
```

(Each run also prints `42`, which `grep` does not keep.)

`forward`: the first `ecall` takes a7 from EX/MEM and a0 from MEM/WB, the
second a7 from EX/MEM: 3 forwards, 5 + 4 = 9 cycles.

```
cycle                 1 2 3 4 5 6 7 8 9
  000 addi a0, x0, 42 F D X M W
  004 addi a7, x0, 1    F D X M W
  008 ecall               F D X M W
  00c addi a7, x0, 10       F D X M W
  010 ecall                   F D X M W
- 014 (past the code)           F D
- 018 (past the code)             F
```

`stall`: each `ecall` has its a7 written right before it: 2 stalls each,
5 + 4 + 4 = 13. (The first one's a0 is ready by the time a7 is.)

```
                                        1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3
  000 addi a0, x0, 42 F D X M W
  004 addi a7, x0, 1    F D X M W
  008 ecall               F D D D X M W
  00c addi a7, x0, 10       F F F D X M W
  010 ecall                       F D D D X M W
- 014 (past the code)               F F F D
- 018 (past the code)                     F
```

`none` reads stale a7 values and never exits (section 4).

### 9.8 `stall_in_redirect_cycle.s`: a stall on the wrong path

```asm
    addi t0, x0, 1
    nop
    nop
    addi t2, x0, 7
    bne  t0, x0, target
    addi t3, t2, 1          # wrong path
    nop                     # wrong path
target:
    addi a7, x0, 10
    nop
    nop
    ecall
```

The `bne` is taken, and every predictor says not taken for it (note 04).

```
$ ./rvsim $T/stall_in_redirect_cycle.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 15
stalls          = 0
forwards        = 0
```

```
                                           1 1 1 1 1 1
cycle                    1 2 3 4 5 6 7 8 9 0 1 2 3 4 5
  000 addi t0, x0, 1     F D X M W
  004 nop                  F D X M W
  008 nop                    F D X M W
  00c addi t2, x0, 7           F D X M W
  010 bne t0, x0, target         F D X M W
x 014 addi t3, t2, 1               F D
x 018 nop                            F
  01c addi a7, x0, 10                  F D X M W
  020 nop                                F D X M W
  024 nop                                  F D X M W
  028 ecall                                  F D X M W
- 02c (past the code)                          F D
- 030 (past the code)                            F
```

In cycle 7 the `bne` is in EX, `addi t2` in MEM and the wrong-path
`addi t3, t2, 1` in ID. The stall unit sees ID reading t2, which MEM
writes, and asks for a stall. But the `bne` redirects in the same cycle
and squashes that instruction, so `pipeline_step()` does not count a
stall: 9 retired + 4 + 2 x 1 redirect = 15 cycles, with either unit.

### 9.9 `fp_load_use.s`: the f registers use the same unit

```asm
    la    t0, values
    flw   ft0, 0(t0)
    flw   ft1, 4(t0)
    fadd.s ft2, ft0, ft1
    fmul.s ft3, ft2, ft2
    fmv.x.w a1, ft3
```

(then the usual exit sequence). The `fadd.s` uses ft1, loaded by the
instruction right before it: a load-use hazard on an f register. 1.5 +
2.5 = 4.0, 4.0 x 4.0 = 16.0, so `a1 = 0x41800000`.

```
$ ./rvsim $T/fp_load_use.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 16
stalls          = 1
forwards        = 7
$ ./rvsim $T/fp_load_use.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 25
stalls          = 10
forwards        = 0
```

`forward`:

```
                                             1 1 1 1 1 1 1
cycle                      1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6
  000 la t0 (lui)          F D X M W
  004 la t0 (addi)           F D X M W
  008 flw ft0, 0(t0)           F D X M W
  00c flw ft1, 4(t0)             F D X M W
  010 fadd.s ft2, ft0, ft1         F D D X M W
  014 fmul.s ft3, ft2, ft2           F F D X M W
  018 fmv.x.w a1, ft3                    F D X M W
  01c addi a7, x0, 10                      F D X M W
  020 nop                                    F D X M W
  024 nop                                      F D X M W
  028 ecall                                      F D X M W
- 02c (past the code)                              F D
- 030 (past the code)                                F
```

Forwards: `la`'s `addi` (1), the first `flw`'s base from EX/MEM (1), the
second `flw`'s base from MEM/WB (1), ft1 for the `fadd.s` from MEM/WB
after the load-use stall (1; ft0's load is in WB in cycle 7, the
`fadd.s`'s second cycle in ID, so ft0 comes from the register file), both
sources of the `fmul.s` from EX/MEM (2), ft3 for `fmv.x.w` from EX/MEM
(1): 7. 11 + 4 + 1 = 16.

`stall`: 2 (`la`'s `addi`) + 2 (first `flw`) + 0 (second `flw`: its
base is written by then) + 2 (`fadd.s`) + 2 (`fmul.s`) + 2 (`fmv.x.w`) =
10, 11 + 4 + 10 = 25.

```
                                             1 1 1 1 1 1 1 1 1 1 2 2 2 2 2 2
cycle                      1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5
  000 la t0 (lui)          F D X M W
  004 la t0 (addi)           F D D D X M W
  008 flw ft0, 0(t0)           F F F D D D X M W
  00c flw ft1, 4(t0)                 F F F D X M W
  010 fadd.s ft2, ft0, ft1                 F D D D X M W
  014 fmul.s ft3, ft2, ft2                   F F F D D D X M W
  018 fmv.x.w a1, ft3                              F F F D D D X M W
  01c addi a7, x0, 10                                    F F F D X M W
  020 nop                                                      F D X M W
  024 nop                                                        F D X M W
  028 ecall                                                        F D X M W
- 02c (past the code)                                                F D
- 030 (past the code)                                                  F
```

### 9.10 `fused_third_operand.s`: the third source of `fmadd.s`

```asm
    la    t0, values
    flw   ft0, 0(t0)
    flw   ft1, 4(t0)
    flw   ft2, 8(t0)
    fmadd.s ft3, ft0, ft1, ft2
    fmv.x.w a1, ft3
```

(then the usual exit sequence). ft2, the third source of the `fmadd.s`,
is loaded right before it. 2.0 x 3.0 + 4.0 = 10.0, `a1 = 0x41200000`.

```
$ ./rvsim $T/fused_third_operand.s --batch --hazard forward | grep -E "$G"
status = ECALL_EXIT   cycles = 16
stalls          = 1
forwards        = 5
$ ./rvsim $T/fused_third_operand.s --batch --hazard stall | grep -E "$G"
status = ECALL_EXIT   cycles = 23
stalls          = 8
forwards        = 0
```

`forward`:

```
                                                   1 1 1 1 1 1 1
cycle                            1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6
  000 la t0 (lui)                F D X M W
  004 la t0 (addi)                 F D X M W
  008 flw ft0, 0(t0)                 F D X M W
  00c flw ft1, 4(t0)                   F D X M W
  010 flw ft2, 8(t0)                     F D X M W
  014 fmadd.s ft3, ft0, ft1, ft2           F D D X M W
  018 fmv.x.w a1, ft3                        F F D X M W
  01c addi a7, x0, 10                            F D X M W
  020 nop                                          F D X M W
  024 nop                                            F D X M W
  028 ecall                                            F D X M W
- 02c (past the code)                                    F D
- 030 (past the code)                                      F
```

The load-use stall comes from the THIRD source: `reads()` checks src3 as
well. Forwards: `la`'s `addi` (1); the loads' base from EX/MEM, MEM/WB,
and none for the third load, three instructions after the `addi` (2);
ft2 from MEM/WB after the stall (1; ft1's load is in WB in cycle 8, the
`fmadd.s`'s second cycle in ID, and ft0's earlier, so both come from the
register file); ft3 for `fmv.x.w` from EX/MEM (1): 5. 11 + 4 + 1 = 16.

`stall`: 2 (`la`'s `addi`) + 2 (first `flw`) + 0 + 0 (the other two
`flw`) + 2 (`fmadd.s`, ft2 right ahead) + 2 (`fmv.x.w`) = 8, so
11 + 4 + 8 = 23 cycles.

```
                                                   1 1 1 1 1 1 1 1 1 1 2 2 2 2
cycle                            1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3
  000 la t0 (lui)                F D X M W
  004 la t0 (addi)                 F D D D X M W
  008 flw ft0, 0(t0)                 F F F D D D X M W
  00c flw ft1, 4(t0)                       F F F D X M W
  010 flw ft2, 8(t0)                             F D X M W
  014 fmadd.s ft3, ft0, ft1, ft2                   F D D D X M W
  018 fmv.x.w a1, ft3                                F F F D D D X M W
  01c addi a7, x0, 10                                      F F F D X M W
  020 nop                                                        F D X M W
  024 nop                                                          F D X M W
  028 ecall                                                          F D X M W
- 02c (past the code)                                                  F D
- 030 (past the code)                                                    F
```

### 9.11 All of them at a glance

Cycles / stalls / forwards, all measured with the default predictor
(none of these programs has a mispredicted branch except
`stall_in_redirect_cycle.s`, which every predictor gets wrong):

| Program | retired | `none` | `stall` | `forward` |
|---|---|---|---|---|
| `distance_1.s` | 6 | 10 / 0 / 0 | 12 / 2 / 0 | 10 / 0 / 1 |
| `distance_2.s` | 7 | 11 / 0 / 0 | 12 / 1 / 0 | 11 / 0 / 1 |
| `distance_3.s` | 8 | 12 / 0 / 0 | 12 / 0 / 0 | 12 / 0 / 0 |
| `load_use.s` | 8 | 12 / 0 / 0 | 18 / 6 / 0 | 13 / 1 / 3 |
| `load_use_distance_2.s` | 9 | 13 / 0 / 0 | 18 / 5 / 0 | 13 / 0 / 3 |
| `load_then_store.s` | 9 | 13 / 0 / 0 | 19 / 6 / 0 | 14 / 1 / 3 |
| `ecall_operands.s` | 5 | 10, `ILLEGAL_INSTRUCTION` | 13 / 4 / 0 | 9 / 0 / 3 |
| `stall_in_redirect_cycle.s` | 9 | 15 / 0 / 0 | 15 / 0 / 0 | 15 / 0 / 0 |
| `fp_load_use.s` | 11 | 15 / 0 / 0 | 25 / 10 / 0 | 16 / 1 / 7 |
| `fused_third_operand.s` | 11 | 15 / 0 / 0 | 23 / 8 / 0 | 16 / 1 / 5 |

`none` never stalls, so its runs that reach the exit take retired + 4
cycles plus 2 per redirect (`ecall_operands.s` ends in a fault instead:
5 + 5 = 10, note 02, section 11), and its values are wrong wherever a
consumer is within distance 2. `stall` and `forward` end every program
with the same registers as the single-cycle model.
