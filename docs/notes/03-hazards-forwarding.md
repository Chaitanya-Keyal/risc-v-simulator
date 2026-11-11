# Hazards and forwarding - when an instruction must wait

## In short

Every cycle the hazard detection unit decides, in ID, whether the instruction
being decoded may start EX next cycle; if not, it stays in ID (IF freezes too)
and a bubble goes into EX. In EX the forwarding unit picks each operand from
the newest place it exists: the EX/MEM latch, the MEM/WB latch, or the value
read from the register file. Two units exist behind one interface, picked
with `--hazard stall|forward` (`naive` and `forwarding` are the old names and
still work):
`stall` (`hazard_naive.c`) has no forwarding, so a consumer waits until its
producer has left WB (3 bubbles for a back-to-back dependence: lab sheet 2's
"naive 3-latch stalling", what `--pipeline` runs);
`forward` (`hazard_forwarding.c`, the default, and `--pipeline-forward`)
forwards from EX/MEM and MEM/WB, so the only data stalls
left are load-use (1 bubble) and, with multi-cycle units (`--latency`),
results still inside a unit.
Both share the checks that do not depend on forwarding: structural hazards
(one instruction may leave EX per cycle, the divider is not pipelined), WAW
hazards (a fast instruction may not overtake a slow one writing the same
register), serialization (`ecall` and `ebreak` wait for older units), and an
ordering rule that keeps memory faults precise when the integer unit is
slow. With the default units (1 cycle each, lab sheet 5) instructions finish
EX in order, so structural, WAW and precise stalls never happen. Structural
and WAW stalls appear with `--latency hp` (Hennessy & Patterson's 4/7/25
cycles) or other unequal latencies, precise ones only with a slow integer
unit (`--latency int=3` or more). `fcsr` needs no hazard logic at all: it is read and
written in EX, in program order (05-floating-point.md).

## Distance: what a dependence costs

Simulator lab sheet 3 looks at a RAW dependence by its distance (consumer
minus producer, in instructions). When the consumer is in ID, the three
older instructions are in ID/EX, EX/MEM and MEM/WB; anything older has
written back. So the cost depends only on the distance:

| Distance | Producer when the consumer is in ID | stalls, `--pipeline` | stalls, `--pipeline-forward` |
|---|---|---|---|
| 1 | EX | 3 | 0 (EX/MEM -> EX next cycle), or 1 if the producer is a load |
| 2 | MEM | 2 | 0 (MEM/WB -> EX next cycle) |
| 3 | WB | 1 (the 3-latch check) | 0 (WB writes the register file before ID reads it) |
| 4 or more | retired | 0 | 0 |

Never a hazard: a producer writing x0, an instruction that writes no
register (store, branch, `ecall`), and an empty latch (a bubble). Missing
one of these makes a pipeline stall forever or for nothing.

The sheet's two policies are the two units here: `--pipeline` uses the
`stall` unit, `--pipeline-forward` the `forward` unit, with the same branch
policy (no prediction, `static-nt`, and a 1-cycle redirect).
On the sheet's programs (`./rvsim prog --pipeline` / `--pipeline-forward`):

| Program | stall: cycles (CPI) | stalls | forward: cycles (CPI) | stalls | fwd EX/MEM | fwd MEM/WB | cycles saved |
|---|---|---|---|---|---|---|---|
| `tests/micro.s` | 15 (3.000) | 6 | 9 (1.800) | 0 | 2 | 1 | 40% |
| `sample1_sum_loop.s` | 108 (2.038) | 40 | 68 (1.283) | 0 | 13 | 11 | 37% |
| `sample2_mem_and_branches.s` | 26 (2.000) | 8 | 18 (1.385) | 0 | 2 | 2 | 31% |
| `tests/sample4_data_hazards.s` | 69 (2.379) | 35 | 36 (1.241) | 2 (load-use) | 9 | 7 | 48% |

Exactly the sheet's reference figures (labs.md has the cycle-by-cycle
charts of `micro.s`).

## The hazards

| Hazard | Example | Who handles it |
|--------|---------|----------------|
| RAW (read after write) | `add t2, t0, t1` right after `addi t1, ...` | forwarding, else a stall |
| load-use | `lw t3, 0(s0)` then `addi t4, t3, 1` | 1 stall even with forwarding: the value exists only after MEM |
| RAW on a unit result (`--latency`) | `fdiv.s ft2, ...` then `fadd.s ft3, ft2, ft2` | stall until the `fdiv` reaches EX/MEM |
| structural (`--latency`) | two instructions finishing EX in the same cycle; a second `fdiv` while the divider is busy | stall |
| WAW (write after write, `--latency`) | `fdiv.s ft2, ...` then `fadd.s ft2, ...` | stall the `fadd` until it would finish after the `fdiv` |
| WAR (write after read) | | cannot happen: operands are read at issue, in program order |
| precise faults | with `--latency int=10`, `lw` from a bad address then `fadd.s` | stall the `fadd` until it would finish after the `lw`, which may still fault |
| control | a mispredicted branch or `jalr` | squash in EX: IF and ID, 2 cycles (the default); only ID, 1 cycle, with `--pipeline`/`--pipeline-forward` (see 04-branch-prediction.md) |

## The interface

`pipeline/hazard_interface.h`:

```c
typedef struct HazardDetector {
    const char* name;
    StallKind (*check)(const struct Pipeline* p, const struct PipeSlot* id);
    ForwardSource (*forward)(const struct Pipeline* p, const struct PipeSlot* ex,
                             RegClass cls, uint32_t reg);
} HazardDetector;
```

`check` returns `STALL_NONE` or the reason (`STALL_RAW`, `STALL_LOAD_USE`,
`STALL_WAW`, `STALL_STRUCTURAL`, `STALL_SERIALIZE`, `STALL_PRECISE`).
`forward` returns
`FWD_NONE`, `FWD_EX_MEM` or `FWD_MEM_WB` for one operand. Register numbers
come with their register file (`RegClass`), so `t0` and `ft0` never match.

## What ID can see

`stage_id` runs after EX in the same simulated cycle `t`, so when it asks
`check`, every older instruction has already moved to where it will be at
the start of cycle `t+1`, which is when the instruction in ID would start
EX:

| Where the producer is | It will be | `stall` | `forward` |
|-----------------------|-----------|-------|------------|
| `p->cur.mem_wb` | in WB now (writing the register file) | stall (3-latch rule) | issue: read the register file |
| `p->next.mem_wb` | in WB in `t+1` | stall (register file not written yet) | issue: forward from MEM/WB |
| `p->next.ex_mem`, not a load | in MEM in `t+1` | stall | issue: forward from EX/MEM |
| `p->next.ex_mem`, a load | in MEM in `t+1` | stall | stall (load-use) |
| `p->fu[i]` | still in a unit | stall | stall |
| already committed | | issue | issue |

`hazard_find_producer()` (`hazard_common.c`) returns the newest older
instruction (largest `seq` below the consumer's) that writes the register and
has not committed, and where it is. `slot_writes()` excludes x0, bubbles,
faulting slots and serializing instructions.

An instruction with latency `L` that issues in cycle `t` runs EX in cycles
`t+1 .. t+L`, so it finishes in `finish = t + L`. The common checks compare
that with the `ex_done` of the instructions already in units.

## The shared checks (`hazard_check_common`)

In this order; the first that fires is the reason counted:

1. **Serialization.** Stall if the instruction in ID is serializing
   (`ecall`, `ebreak`) and any unit is still busy. CSR instructions are not
   serializing: they run in EX like any other instruction, their `rs1` is
   forwarded and their `rd` is forwarded to younger readers.
2. **Structural.** Stall if some instruction in a unit has
   `ex_done == finish` (EX/MEM can take one instruction per cycle), or if the
   instruction needs an unpipelined unit (`div`) that holds another
   instruction.
3. **WAW.** Stall if an instruction in a unit writes the same register and
   finishes later (`ex_done > finish`). Otherwise the older, slower write
   would land last and leave the wrong value.
4. **Precise faults.** Stall if a load or store in a unit finishes later
   (`ex_done > finish`). A load or store learns in MEM that its address is
   bad, and by then nothing younger may have committed. Loads and stores
   use the integer unit, so this only fires when it is slower than another
   unit (`--latency int=3` or more).
5. **An `ecall`'s result.** Stall (counted as RAW) if the instruction reads
   `a0` or `fa0` and an older `ecall` has not reached WB yet: a syscall may
   write them, at commit, too late to forward.

Then each unit adds its own RAW rule.

## The stall unit (`hazard_naive.c`)

```c
if (hazard_find_producer(p, id, cls[i], reg[i], &producer) != PRODUCER_NONE)
    return STALL_RAW;      /* in EX or MEM */
const PipeSlot* wb = &p->cur.mem_wb;   /* in WB this cycle */
if (slot_writes(wb, cls[i], reg[i]) && wb->seq < id->seq) return STALL_RAW;
...
static ForwardSource naive_forward(...) { return FWD_NONE; }
```

This is lab sheet 2's "naive 3-latch stalling": the instruction in ID
waits while its producer is in any of the ID/EX, EX/MEM or MEM/WB latches,
that is in EX, MEM or WB, and reads the register file once the producer has
gone. So a consumer right behind its producer loses 3 cycles. (Patterson &
Hennessy's register file, written in the first half of a cycle and read in
the second, would let it read in the producer's WB cycle: 2 bubbles. The
lab sheet's check does not rely on that, and its reference figures count
3.) With `docs/examples/pipeline_basics.s`, plain `--pipeline` (`0x10` is
`addi t1`, `0x14` the `add`):

```
$ ./rvsim docs/examples/pipeline_basics.s --pipeline --trace
[cycle 8] IF 0x00000014 | ID 0x00000010 | EX 0x0000000c | MEM 0x00000008 | WB ----------
[cycle 9] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008   IF stall, ID stall: raw
[cycle 10] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM 0x00000010 | WB 0x0000000c   IF stall, ID stall: raw
[cycle 11] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB 0x00000010   IF stall, ID stall: raw
```

The `add` needs `t1` from `addi t1` (in EX in cycle 9). It waits while that
`addi` is in EX, MEM and WB (cycles 9-11) and issues in cycle 12. The program
takes 26 cycles, against 15 with forwarding.

## The forward unit (`hazard_forwarding.c`)

The textbook conditions (Patterson & Hennessy), for operand rs1 (rs2, rs3 and
FP operands the same way):

```
if (EX/MEM.RegWrite and EX/MEM.rd != 0 and EX/MEM.rd == ID/EX.rs1)
    ForwardA = EX/MEM                    (the newer value wins)
else if (MEM/WB.RegWrite and MEM/WB.rd != 0 and MEM/WB.rd == ID/EX.rs1)
    ForwardA = MEM/WB
else
    ForwardA = register file
```

and the code, where `slot_writes` is "RegWrite and rd != 0 and rd matches,
in the same register file":

```c
static ForwardSource forwarding_forward(const Pipeline* p, const PipeSlot* ex,
                                        RegClass cls, uint32_t reg) {
    const PipeSlot *mem = &p->cur.ex_mem, *wb = &p->cur.mem_wb;
    if (slot_writes(mem, cls, reg) && mem->seq < ex->seq) return FWD_EX_MEM;
    if (slot_writes(wb, cls, reg) && wb->seq < ex->seq) return FWD_MEM_WB;
    return FWD_NONE;
}
```

`forward()` in `pipeline_stages.c` applies the choice to `src1..src3` before
`compute` runs, and counts it (`forwards` and `forwarded from = EX/MEM
.., MEM/WB ..` in the statistics, `fwd_ex`/`fwd_mem` in the summary line).

The hazard detection that goes with it:

```c
case PRODUCER_IN_UNIT:  return STALL_RAW;            /* still being computed */
case PRODUCER_EX_MEM:   if (producer->h->mem == MEM_LOAD) return STALL_LOAD_USE;
```

which is the textbook load-use check (`ID/EX.MemRead and ID/EX.rd` matches a
source of the instruction in IF/ID), generalised to multi-cycle units.

Load-use in `pipeline_basics.s` (cycle 9, plain `--batch` or
`--pipeline-forward`): `addi t4, t3, 1` (`0x20`) waits one cycle for
`lw t3` (`0x1c`), then gets `t3` from MEM/WB:

```
[cycle 9] IF 0x00000024 | ID 0x00000020 | EX 0x0000001c | MEM 0x00000018 | WB 0x00000014   IF stall, ID stall: load-use
[cycle 10] IF 0x00000024 | ID 0x00000020 | EX ---------- | MEM 0x0000001c | WB 0x00000018
[cycle 11] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM ---------- | WB 0x0000001c
```

## Structural and WAW hazards in action

These need units of different latencies, so they only show with
`--latency`. `docs/examples/waw_structural.s` with `--latency hp` (`0x10`
is the first `fdiv`, then `0x14` `fadd`, `0x18` `fdiv`, `0x1c` and `0x20`
the `fmul`s):

```
fdiv.s ft2, ft0, ft1      # div, 25 cycles, not pipelined
fadd.s ft2, ft0, ft1      # WAW with the fdiv
fdiv.s ft3, ft0, ft0      # the divider is busy
fmul.s ft4, ft0, ft1      # mul, 7 cycles, pipelined
fmul.s ft5, ft1, ft1
```

```
$ ./rvsim docs/examples/waw_structural.s --batch --latency hp --trace
[cycle 10] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB ----------   IF stall, ID stall: waw   units: fdiv.s
  ...
[cycle 29] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB ----------   IF stall, ID stall: waw   units: fdiv.s
[cycle 30] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB ----------   IF stall, ID stall: structural   units: fdiv.s
[cycle 31] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB ----------   units: fdiv.s
[cycle 32] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM ---------- | WB ----------   IF stall, ID stall: structural   units: fdiv.s, fadd.s
[cycle 33] IF 0x0000001c | ID 0x00000018 | EX ---------- | MEM ---------- | WB ----------   IF stall, ID stall: structural   units: fdiv.s, fadd.s
[cycle 34] IF 0x0000001c | ID 0x00000018 | EX ---------- | MEM ---------- | WB ----------   units: fadd.s
[cycle 35] IF 0x00000020 | ID 0x0000001c | EX 0x00000018 | MEM 0x00000010 | WB ----------   units: fdiv.s
[cycle 36] IF 0x00000024 | ID 0x00000020 | EX 0x0000001c | MEM 0x00000014 | WB 0x00000010   units: fdiv.s, fmul.s
[cycle 37] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM ---------- | WB 0x00000014   units: fdiv.s, fmul.s, fmul.s
```

* The first `fdiv` runs EX in cycles 10-34. The `fadd` (4 cycles) would
  finish first, so it waits (WAW) until cycle 29. Issued in cycle 30 it would
  finish in cycle 34, the same cycle as the `fdiv`, so it waits once more
  (structural). It issues in cycle 31 and finishes in cycle 35, one cycle
  after the `fdiv`. Final `ft2 = 14.0`: the `fadd`'s value, as program order
  requires.
* The second `fdiv` waits for the divider in cycles 32-33 (structural) and
  starts EX in cycle 35, when the first one has left it.
* The two `fmul`s issue on consecutive cycles: the multiplier is pipelined,
  so both are inside it at once (`units: fdiv.s, fmul.s, fmul.s`).

With the default 1-cycle units the same program runs in 15 cycles (11
instructions + 4) without a single stall: every instruction leaves EX the
cycle after it entered, in program order, so nothing can overtake anything.

## Stall accounting

Each cycle that ID holds an instruction adds 1 to one of the `stall kinds`
counters (`stats.stalls[]`), with the first reason found, in the order
serialize, structural, WAW, precise, RAW/load-use. Cycles in which ID holds
an instruction for a breakpoint or the `--max-cycles` limit are not stalls
and are not counted. The counts are added when the instruction commits, so
an instruction behind the exit `ecall` adds nothing; `stalls =` is their
sum, the lab sheet's counter. `squashed` counts
wrong-path instructions thrown away, `forwards` the operands taken
from EX/MEM or MEM/WB.

## Stall vs forward, measured

The default pipeline (2-bit predictor, 2-cycle mispredict penalty, 1-cycle
units), only the hazard unit changed (`./rvsim prog --batch --hazard
stall|forward`):

| program | instructions | stall: cycles (CPI) | forward: cycles (CPI) | stall: RAW stalls | forward: RAW + load-use stalls |
|---|---|---|---|---|---|
| `sample1_sum_loop.s` | 53 | 99 (1.87) | 59 (1.11) | 40 | 0 + 0 |
| `raw_chain.s` | 34 | 113 (3.32) | 38 (1.12) | 75 | 0 + 0 |
| `load_use.s` | 64 | 162 (2.53) | 86 (1.34) | 90 | 0 + 14 |
| `fp_chain.s` | 25 | 75 (3.00) | 33 (1.32) | 44 | 0 + 2 |
| `long_latency.s` | 42 | 97 (2.31) | 46 (1.10) | 51 | 0 + 0 |
| `bubble_sort.s` | 526 | 1092 (2.08) | 652 (1.24) | 494 | 0 + 54 |
| `matmul_int.s` | 1186 | 3817 (3.22) | 1322 (1.11) | 2575 | 0 + 80 |
| `matmul_float.s` | 551 | 1751 (3.18) | 627 (1.14) | 1160 | 0 + 36 |
| `sieve.s` | 1045 | 2717 (2.60) | 1229 (1.18) | 1594 | 0 + 106 |
| `fibonacci.s` | 31172 | 81691 (2.62) | 41922 (1.34) | 44067 | 0 + 4298 |

What it shows:

* Forwarding removes every RAW stall, integer and FP alike: with 1-cycle
  units every result is in EX/MEM the cycle after it is computed.
  `raw_chain.s` goes from CPI 3.32 to 1.12, `fp_chain.s` from 3.00 to 1.32.
* Load-use stalls remain, one per dependent load (`fibonacci.s` restores
  `ra` and saved registers and uses them at once; `flw` then an FP use is
  the same thing).
* With `--latency hp` the FP and M programs stay slow either way:
  `fp_chain.s` 153 / 110 cycles, `long_latency.s` 338 / 300,
  `matmul_int.s` 4201 / 1706 (`mul` takes 7 cycles). A 25-cycle divide
  cannot be forwarded around, only waited for, and structural and WAW
  stalls appear (`long_latency.s`: 122 structural, 43 WAW with forwarding).

## Demo

```bash
./rvsim tests/micro.s --pipeline --diagram                          # lab sheet 3: 6 stalls
./rvsim tests/micro.s --pipeline-forward --diagram                  # 0 stalls, fwd_ex=2 fwd_mem=1
./rvsim tests/sample4_data_hazards.s --pipeline-forward | tail -1   # load_use=2
./rvsim docs/examples/pipeline_basics.s --pipeline --trace           # 3-cycle RAW stalls (lab sheet 2)
./rvsim docs/examples/pipeline_basics.s --batch --trace              # load-use, forwarding (the default)
./rvsim docs/examples/hazards.s --batch --trace                      # load-use, RAW, control
./rvsim docs/examples/hazards.s --batch --latency hp --trace         # + RAW on a unit result
./rvsim docs/examples/waw_structural.s --batch --latency hp --trace  # WAW, structural
./rvsim tests/programs/algorithms/matmul_int.s --batch --hazard stall | sed -n '/^pipeline /,$p'
./rvsim tests/programs/algorithms/matmul_int.s --batch | sed -n '/^pipeline /,$p'
```

## Likely viva questions

* **Why is a load-use stall still needed with forwarding?** The loaded value
  only exists at the end of MEM, but the consumer needs it at the start of
  EX, one cycle earlier. Forwarding from MEM/WB after one bubble is the
  earliest possible. It applies whatever the consumer does with the value:
  an ALU operand, a branch operand, store data or an address base.
* **Why does a distance-3 dependence need no forwarding path?** The
  producer is in WB while the consumer is in ID, and WB writes the register
  file in the first half of the cycle, before ID reads it.
* **What would a MEM -> MEM path save?** `lw t0, ...` followed by `sw t0,
  ...` needs the loaded value only in the store's MEM stage, one cycle
  after the load's MEM, so a MEM/WB -> MEM path would remove that load-use
  stall. Here the store still waits one cycle (lab sheet 3, section 11).
* **Why does EX/MEM have priority over MEM/WB?** If both hold a write to the
  same register, EX/MEM holds the younger instruction, whose value is the
  one program order wants.
* **Why must x0 never be forwarded?** An instruction "writing" x0 produces a
  value, but x0 must still read as 0. `slot_writes` returns false for x0.
* **How many cycles does the stall unit lose on a back-to-back dependence?**
  3: the consumer waits in ID while the producer is in EX, MEM and WB (the
  lab sheet's 3-latch check). With a register file written in the first
  half of the cycle and read in the second it could read during the
  producer's WB: 2.
* **What is a WAW hazard and why does it exist here but not in the integer
  pipeline?** Two writes to one register completing in the wrong order. With
  one latency for everything (the default, lab sheet 5's 1-cycle units),
  instructions finish in order and it cannot happen. With `--latency hp`, a
  25-cycle divider and a 4-cycle adder, a later `fadd` would finish first.
* **What is a structural hazard here?** Two instructions wanting the same
  hardware in the same cycle: the EX/MEM latch (one result per cycle) or the
  unpipelined divider. Again only with multi-cycle units (`--latency`).
* **Why does `fcsr` need no forwarding or stall?** It is read and written in
  EX, in program order, and no branch squashes an instruction that has
  reached EX (branches resolve in EX), so each instruction sees exactly the
  flags of the older ones. The f registers are written in WB, so they need
  forwarding like the x registers. (A fault in an older instruction does
  squash younger ones that ran EX; it restores `fcsr`, see
  05-floating-point.md.)
* **Why can a WAR hazard not happen?** Instructions read their operands in ID
  in program order, before any younger instruction can write.
* **Where is a stall implemented?** `stage_id`: the instruction is copied
  back into `next.if_id` instead of `next.id_ex`, which stays a bubble, and
  `stage_if` does not fetch because IF/ID is occupied.

## Likely code changes

| Change | Where |
|--------|-------|
| forward only from EX/MEM (no MEM/WB path) | `forwarding_forward()`: drop the MEM/WB line; in `forwarding_check()` stall when the producer is `PRODUCER_MEM_WB` |
| count stalls per instruction kind, or per register | `stage_id()` where `p->pending_stalls[why]++`, and where `stage_wb()` adds a committed slot's `stalls` |
| let the stall unit read in the producer's WB cycle (2 bubbles) | drop the `p->cur.mem_wb` check in `naive_check()`; the lab sheet's figures then no longer match |
| count forwards per register or per path and operand | `forward()` in `pipeline_stages.c` (where `fwd_ex`/`fwd_mem` are counted), added up in `count_commit()`, printed in `pipeline_print_stats()` |
| let FP results bypass EX/MEM (forward from the end of a unit) | in `forwarding_check()`, allow a producer in a unit whose `ex_done == p->cycle + 1`, and add that source to `forward()` |
| a third hazard unit | a new `hazard_*.c` defining a `HazardDetector`, listed in `hazard_detector_find()` and the Makefile |
| ignore WAW (to see what goes wrong) | remove the WAW loop in `hazard_check_common()`; `tests/programs/hazards/long_latency.s` then fails |
