# Hazards and forwarding - when an instruction must wait

## In short

Every cycle the hazard detection unit decides, in ID, whether the instruction
being decoded may start EX next cycle; if not, it stays in ID (IF freezes too)
and a bubble goes into EX. In EX the forwarding unit picks each operand from
the newest place it exists: the EX/MEM latch, the MEM/WB latch, or the value
read from the register file. Three units exist behind one interface, picked
with `--hazard none|stall|forward` (`naive` and `forwarding` are the old
names and still work):
`none` (`hazard_none.c`, lab 2's pipeline, `--lab 2`, see below) stalls
for nothing and forwards nothing, so a consumer closer than 3 instructions to
its producer reads a stale value;
`stall` (`hazard_naive.c`) has no forwarding, so a consumer waits while its
producer is in EX or MEM and reads the register file in the producer's WB
cycle (written in the first half, read in the second): 2 bubbles for a
back-to-back dependence. `--pipeline` keeps lab sheet 2's "naive 3-latch
stalling", which also waits for WB (3 bubbles);
`forward` (`hazard_forwarding.c`, the default: plain `--batch`, labs 3-5,
the debugger, and `--pipeline-forward`) forwards from EX/MEM and MEM/WB, so the only data stalls
left are load-use (1 bubble) and, with multi-cycle units (`--latency`),
results still inside a unit.
Every option is independent: `--hazard X` alone keeps the default 2-bit
predictor; lab 3's pipeline (no prediction: `static-nt`, no BTB) is `--lab 3
--hazard X`. An `ecall` reads `a7` and `a0` as source operands, so it
waits for them or gets them forwarded like any other instruction (except
under `--pipeline*`, where it reads them at WB).
All three share the checks that do not depend on forwarding: structural hazards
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

| Distance | Producer when the consumer is in ID | stalls, `--hazard stall` | stalls, `--pipeline` | stalls, `--hazard forward` / `--pipeline-forward` |
|---|---|---|---|---|
| 1 | EX | 2 | 3 | 0 (EX/MEM -> EX next cycle), or 1 if the producer is a load |
| 2 | MEM | 1 | 2 | 0 (MEM/WB -> EX next cycle) |
| 3 | WB | 0 (WB writes the register file before ID reads it) | 1 (the 3-latch check) | 0 |
| 4 or more | retired | 0 | 0 | 0 |

With `--hazard none` nothing stalls: at distance 1 or 2 the consumer reads
the old value, from distance 3 on the right one. That is why the lab 2
sample programs keep two independent instructions or `nop`s between a
producer and its consumer.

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

| Where the producer is | It will be | `none` | `stall` | `forward` |
|-----------------------|-----------|--------|-------|------------|
| `p->cur.mem_wb` | in WB now (writing the register file) | issue | issue: read the register file (stall only under `--pipeline*`, the 3-latch rule) | issue: read the register file |
| `p->next.mem_wb` | in WB in `t+1` | issue (stale) | stall (register file not written yet) | issue: forward from MEM/WB |
| `p->next.ex_mem`, not a load | in MEM in `t+1` | issue (stale) | stall | issue: forward from EX/MEM |
| `p->next.ex_mem`, a load | in MEM in `t+1` | issue (stale) | stall | stall (load-use) |
| `p->fu[i]` | still in a unit | issue (stale) | stall | stall |
| already committed | | issue | issue | issue |

`hazard_find_producer()` (`hazard_common.c`) returns the newest older
instruction (largest `seq` below the consumer's) that writes the register and
has not committed, and where it is. `slot_writes()` excludes x0, bubbles,
faulting slots and serializing instructions. Which registers an instruction
reads comes from `slot_sources()` (`pipeline_state.c`): its `rs1..rs3`, but
for an `ecall` `a7` (the service) and `a0` (its argument), as in the
reference implementation; `stage_wb` then hands the values read to the
handler (`exec_commit_ecall()`). Under `--pipeline*` an `ecall` reads
nothing in ID and the handler reads the register file at WB.

An instruction with latency `L` that issues in cycle `t` runs EX in cycles
`t+1 .. t+L`, so it finishes in `finish = t + L`. The common checks compare
that with the `ex_done` of the instructions already in units.

## The shared checks (`hazard_check_units`, `hazard_check_common`)

`hazard_check_units()` (checks 1-4) keeps the pipeline itself working and
runs for every unit, `none` included; `hazard_check_common()` adds check 5
and is what `stall` and `forward` call. In this order; the first that fires
is the reason counted:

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
   write them, at commit, too late to forward. (With `none` this check is
   skipped too, so such a read can be stale.)

Then `stall` and `forward` add their own RAW rule; `none` adds nothing.

## The stall unit (`hazard_naive.c`)

```c
slot_sources(p, id, cls, reg);
...
if (hazard_find_producer(p, id, cls[i], reg[i], &producer) != PRODUCER_NONE)
    return STALL_RAW;      /* in EX or MEM */
const PipeSlot* wb = &p->cur.mem_wb;   /* in WB this cycle */
if (p->lab_sheets_2_3 && slot_writes(wb, cls[i], reg[i]) && wb->seq < id->seq)
    return STALL_RAW;
...
static ForwardSource naive_forward(...) { return FWD_NONE; }
```

The instruction in ID waits while its producer is in EX or MEM and reads
the register file in the producer's WB cycle (Patterson & Hennessy's
register file, written in the first half of a cycle and read in the
second). So a consumer right behind its producer loses 2 cycles: the
reference implementation's timing. With `docs/examples/pipeline_basics.s`
and `--hazard stall` (no branches, so lab 3's timing too; `0x10` is `addi
t1`, `0x14` the `add`):

```
$ ./rvsim docs/examples/pipeline_basics.s --batch --hazard stall --trace
[cycle     7] IF 0x00000014 | ID 0x00000010 | EX 0x0000000c | MEM 0x00000008 | WB ----------
[cycle     8] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008
[cycle     9] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM 0x00000010 | WB 0x0000000c
[cycle    10] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB 0x00000010
[cycle    11] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM ---------- | WB ----------
```

Each line is what every stage holds in that cycle (the reference ui/'s
`print_stage_line()`), with no reasons: a stall shows as the same pcs staying
in IF and ID while a bubble (`----------`) enters EX. The reason is in
`--diagram` (`ID  ID  ID` in the instruction's row) and in the debugger's
`step`, which marks the `add` in ID with `stall: raw`.

The `add` waits while the `addi` is in EX and MEM (cycles 8-9) and reads
`t1` in cycle 10, while the `addi` writes it. The program takes 24 cycles
with 10 stalls, 2 each for `la`'s `addi` (on its `lui`), the `add`, the
`sw` (on `t2`), the `addi t4` (on the load) and the `ecall` (on `addi a7`).

Lab sheet 2's "naive 3-latch stalling" also waits while the producer is in
WB (the MEM/WB latch), so the same dependence costs 3 cycles there; the
check runs only with `p->lab_sheets_2_3`, which `--pipeline` and
`--pipeline-forward` set, and the sheet's reference figures count 3. Plain
`--pipeline`:

```
$ ./rvsim docs/examples/pipeline_basics.s --pipeline --trace
[cycle     8] IF 0x00000014 | ID 0x00000010 | EX 0x0000000c | MEM 0x00000008 | WB ----------
[cycle     9] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008
[cycle    10] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM 0x00000010 | WB 0x0000000c
[cycle    11] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB 0x00000010
[cycle    12] IF 0x00000018 | ID 0x00000014 | EX ---------- | MEM ---------- | WB ----------
[cycle    13] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM ---------- | WB ----------
```

The `add` needs `t1` from `addi t1` (in EX in cycle 9). It waits while that
`addi` is in EX, MEM and WB (cycles 9-11) and issues in cycle 12. The program
takes 26 cycles, against 15 with forwarding. (It starts a cycle later than
under `--hazard stall`: `la`'s `addi` waits 3 cycles for its `lui`, not 2,
and the `ecall` reads `a7` at WB, so it never waits.)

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

`forward()` in `pipeline_stages.c` applies the choice to `src1..src3` (the
registers `slot_sources()` names, so an `ecall`'s `a7` and `a0` too) before
`compute` runs, and counts it (`forwards` in the statistics, and with
`--stats` `forwarded from = EX/MEM .., MEM/WB ..` and `fwd_ex`/`fwd_mem` in
the summary line).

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
[cycle     9] IF 0x00000024 | ID 0x00000020 | EX 0x0000001c | MEM 0x00000018 | WB 0x00000014
[cycle    10] IF 0x00000024 | ID 0x00000020 | EX ---------- | MEM 0x0000001c | WB 0x00000018
[cycle    11] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM ---------- | WB 0x0000001c
```

## No hazard handling (`hazard_none.c`)

Lab 2's pipeline (`--lab 2`; `--hazard none` alone is the same unit with
the 2-bit predictor and the full statistics block): `none_check()` is just `hazard_check_units()` and
`none_forward()` always returns `FWD_NONE`, so a consumer gets whatever the
register file held when it was in ID. A wrong answer is the expected
result here, as in the reference implementation (the `--hazard none`
goldens in `tests/reference/lab3_hazards/` record it: `h3_kernel` prints
`510791112` instead of `1939`).
`tests/sample1_sum_loop.s` with `--lab 2` ends after 13 instructions: its
loop reads stale values and leaves early, its print `ecall` reads a stale
`a7 = 0` (`[warning] unhandled ecall a7=0 at pc=0x00000030 (ignored)`), the
exit `ecall` reads a stale `a7 = 1` and prints `a0` (0) instead of exiting,
and the program runs off the end of its code into `ILLEGAL_INSTRUCTION`.

Plain `--batch` is not lab 2's pipeline any more: it is the finished one
(`forward`, `2bit`), so `./rvsim tests/sample1_sum_loop.s --batch` gives the
right answer in 59 cycles. No hazard handling only runs when asked for.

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
[cycle    10] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB ----------
  ...
[cycle    31] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM ---------- | WB ----------
[cycle    32] IF 0x0000001c | ID 0x00000018 | EX 0x00000014 | MEM ---------- | WB ----------
[cycle    33] IF 0x0000001c | ID 0x00000018 | EX 0x00000010 | MEM ---------- | WB ----------
[cycle    34] IF 0x0000001c | ID 0x00000018 | EX 0x00000010 | MEM ---------- | WB ----------
[cycle    35] IF 0x00000020 | ID 0x0000001c | EX 0x00000018 | MEM 0x00000010 | WB ----------
[cycle    36] IF 0x00000024 | ID 0x00000020 | EX 0x0000001c | MEM 0x00000014 | WB 0x00000010
[cycle    37] IF 0x00000028 | ID 0x00000024 | EX 0x00000020 | MEM ---------- | WB 0x00000014
```

(EX shows an instruction still inside a unit when no new one entered EX,
so it shows `0x10` again in cycles 33-34.) The trace gives no reasons and
no units; `--stats` counts them (`stall kinds = raw 3, load-use 0, waw 20,
structural 3, serialize 21, precise 0`) and the debugger's `step` shows
them cycle by cycle:

```
$ ./rvsim docs/examples/waw_structural.s --latency hp
(sim) step 29
status = RUNNING   cycles = 29
(sim) step
status = RUNNING   cycles = 30
pipeline after cycle 30 (stage: instruction it held)
  IF   0x00000018  fdiv.s ft3, ft0, ft0             stall
  ID   0x00000014  fadd.s ft2, ft0, ft1             stall: structural
  EX   -
  MEM  -
  WB   -
  in div   unit: 0x00000010  fdiv.s ft2, ft0, ft1  (finishes EX in cycle 34)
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
  so both are inside it at once (after cycle 37 `step` lists `in mul unit`
  twice, next to the second `fdiv` in the divider).
* The `ecall` then waits 21 cycles (serialize) for the units to empty.

With the default 1-cycle units the same program runs in 15 cycles (11
instructions + 4) without a single stall: every instruction leaves EX the
cycle after it entered, in program order, so nothing can overtake anything.

## Stall accounting

Each cycle that ID holds an instruction adds 1 to one of the `stall kinds`
counters (`stats.stalls[]`), with the first reason found, in the order
serialize, structural, WAW, precise, RAW/load-use. Cycles in which ID holds
an instruction for a breakpoint are not stalls and are not counted. The counts are added when the instruction commits, so
an instruction behind the exit `ecall` adds nothing; `stalls =` is their
sum, the lab sheet's counter (`stall kinds` is printed with `--stats`).
`squashed` counts wrong-path instructions thrown away by redirects (not
those drained after a fault), `forwards` the operands taken from EX/MEM or
MEM/WB.

## Stall vs forward, measured

The default pipeline (2-bit predictor, 2-cycle mispredict penalty, 1-cycle
units, as in labs 4 and 5), only the hazard unit changed (`./rvsim prog
--batch --hazard stall|forward --stats`):

| program | instructions | stall: cycles (CPI) | forward: cycles (CPI) | stall: RAW stalls | forward: RAW + load-use stalls |
|---|---|---|---|---|---|
| `sample1_sum_loop.s` | 53 | 89 (1.68) | 59 (1.11) | 30 | 0 + 0 |
| `raw_chain.s` | 38 | 102 (2.68) | 42 (1.11) | 60 | 0 + 0 |
| `load_use.s` | 69 | 147 (2.13) | 91 (1.32) | 70 | 0 + 14 |
| `fp_chain.s` | 27 | 67 (2.48) | 35 (1.30) | 34 | 0 + 2 |
| `long_latency.s` | 47 | 97 (2.06) | 51 (1.09) | 46 | 0 + 0 |
| `bubble_sort.s` | 551 | 988 (1.79) | 677 (1.23) | 365 | 0 + 54 |
| `matmul_int.s` | 1243 | 3131 (2.52) | 1379 (1.11) | 1832 | 0 + 80 |
| `matmul_float.s` | 603 | 1522 (2.52) | 679 (1.13) | 879 | 0 + 36 |
| `sieve.s` | 1056 | 2218 (2.10) | 1240 (1.17) | 1084 | 0 + 106 |
| `fibonacci.s` | 33325 | 73105 (2.19) | 44075 (1.32) | 33328 | 0 + 4298 |

With `--lab 3` added it is lab 3's pipeline, with no prediction: every
taken branch and every `jal` costs 2 cycles. `sample1_sum_loop.s` then takes
109 / 79 cycles, `matmul_int.s` 3235 / 1483.

What it shows:

* Forwarding removes every RAW stall, integer and FP alike: with 1-cycle
  units every result is in EX/MEM the cycle after it is computed.
  `raw_chain.s` goes from CPI 2.68 to 1.11, `fp_chain.s` from 2.48 to 1.30.
* Load-use stalls remain, one per dependent load (`fibonacci.s` restores
  `ra` and saved registers and uses them at once; `flw` then an FP use is
  the same thing).
* With `--latency hp` the FP and M programs stay slow either way:
  `fp_chain.s` 143 / 112 cycles, `long_latency.s` 333 / 302,
  `matmul_int.s` 3515 / 1763 (`mul` takes 7 cycles). A 25-cycle divide
  cannot be forwarded around, only waited for, and structural and WAW
  stalls appear (`long_latency.s`: 120 structural, 43 WAW with forwarding).

## Demo

```bash
./rvsim tests/micro.s --pipeline --diagram                          # lab sheet 3: 6 stalls
./rvsim tests/micro.s --pipeline-forward --diagram                  # 0 stalls, fwd_ex=2 fwd_mem=1
./rvsim tests/sample4_data_hazards.s --pipeline-forward | tail -1   # load_use=2
./rvsim docs/examples/pipeline_basics.s --pipeline --trace           # 3-cycle RAW stalls (lab sheet 2)
./rvsim docs/examples/pipeline_basics.s --batch --hazard stall --diagram   # 2-cycle RAW stalls (lab 3)
./rvsim docs/examples/pipeline_basics.s --batch --trace              # load-use, forwarding
./rvsim tests/sample1_sum_loop.s --batch --lab 2                     # no hazard handling: stale a7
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
  file in the first half of the cycle, before ID reads it. (Lab sheet 2's
  3-latch check, `--pipeline`, stalls for it anyway.)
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
  2: the consumer waits in ID while the producer is in EX and MEM, and reads
  the register file during the producer's WB (written in the first half of
  the cycle, read in the second). 1 at distance 2. Under `--pipeline` (the
  lab sheet's 3-latch check, which also waits for WB) 3 and 2.
* **Does `ecall` take part in hazards?** Yes: it reads `a7` and `a0` as
  source operands (`slot_sources()`), so it waits for them with `stall`,
  gets them forwarded with `forward` (counted in `forwards`), and reads
  stale values with `none`; the handler uses the values read. It writes
  nothing a younger instruction can forward, so a reader of `a0`/`fa0` waits
  until it commits. Under `--pipeline*` it reads them at WB instead.
* **What does `--hazard none` do, and why have it?** Nothing: no stalls, no
  forwarding, as in lab 2's reference pipeline, whose goldens record the
  wrong results such a pipeline gives. Only the checks that keep the
  pipeline itself working (multi-cycle units, precise faults) remain.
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
| make the stall unit always wait for WB too (3 bubbles, the lab sheets' 3-latch rule) | drop `p->lab_sheets_2_3 &&` from the `p->cur.mem_wb` check in `naive_check()`; the reference goldens then no longer match |
| make `ecall` read `a7`/`a0` at WB again (no hazard on them) | `slot_sources()` in `pipeline_state.c`, the `ecall` branch in `stage_id()` and `stage_wb()` (what `lab_sheets_2_3` already does) |
| count forwards per register or per path and operand | `forward()` in `pipeline_stages.c` (where `fwd_ex`/`fwd_mem` are counted), added up in `count_commit()`, printed by `pipeline_format_stats()` (the graded block) or `pipeline_print_details()` (`--stats`) |
| let FP results bypass EX/MEM (forward from the end of a unit) | in `forwarding_check()`, allow a producer in a unit whose `ex_done == p->cycle + 1`, and add that source to `forward()` |
| another hazard unit | a new `hazard_*.c` defining a `HazardDetector` (`hazard_none.c` is the smallest example), listed in `hazard_detector_find()` and the Makefile |
| ignore WAW (to see what goes wrong) | remove the WAW loop in `hazard_check_units()`; `tests/programs/hazards/long_latency.s` then fails |
