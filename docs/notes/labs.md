# The labs - what each sheet asks and where it is in this code

## In short

The course's labs build this simulator one piece at a time on the handout
`riscv_sim_base`. Simulator lab sheet 2 (week 7) is the pipeline, lab sheet
3 (after the midsem) adds the hazard detection unit and forwarding, lab
sheet 4 branch prediction and lab sheet 5 floating point (RV32F).

Three kinds of reference exist, and they do not agree everywhere:

* **The course's evaluator** (`tests/evaluator/`): the final evaluation
  builds the submission with the course's reference `ui/` swapped in and
  grades `./rvsim prog.s --batch <options>` on 5 hidden programs (registers
  and counters). It is the finished simulator (defaults `--hazard forward
  --predictor 2bit`, every option independent), and this simulator is
  graded full marks by it on everything it can grade (`make check`,
  `tests/check_evaluator.py`). See "The course's evaluation" below.
* **The course's sample tests** (`tests/reference/`): three programs per
  lab with the reference simulator's complete output for every run, made
  with each lab's own reference simulator. Every one is reproduced, byte
  for byte apart from the f-register block the evaluator's `ui/` no longer
  prints (`tests/check_reference.py`; labs 1-3 with `--lab N`). How they
  differ from the sheets is in "The reference implementation's tests"
  below.
* **The lab sheets' tables.** Sheets 2 and 3's figures need a slightly
  different pipeline (stalls that also wait for WB, 1-cycle flushes);
  `--pipeline` and `--pipeline-forward` keep it, so those figures are
  reproduced too. Sheet 4's figures all hold in the reference's pipeline.
  Sheet 5's programs were not handed out; see its section.

```
$ ./rvsim tests/reference/lab3_hazards/h3_kernel.s --batch --lab 3 --hazard forward
1939
...
pipeline        = 5-stage, hazard unit 'forward'
retired         = 321
CPI             = 1.436
stalls          = 36
forwards        = 191
redirects       = 50
squashed        = 100
$ ./rvsim tests/sample1_sum_loop.s --pipeline
...
pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038 fwd_ex=0 fwd_mem=0 load_use=0
```

How to run all of it for a demo or an evaluation: `RUNNING.md` at the top
of the repository.

## Where the labs are

| Sheet | Topic | Here |
|-------|-------|------|
| Lab sheets 1-3 | MIPS on MARS: basics, floating point, functions, recursion, `sbrk` | (assembly practice) |
| Lab sheet 4 | RISC-V on RARS: RV32IMF programs, input, `sbrk` | the assembler and syscalls accept these programs |
| Lab sheet 5 | RARS MMIO and bitmap display | not modelled (assignment.md, assumption 9) |
| Simulator lab sheet 1 | simulator basics (the handout) | 01-simulator-basics.md |
| **Simulator lab sheet 2** (W7) | **a five-stage pipeline: naive stalling, branches resolved in EX** | `--pipeline`, 02-pipeline.md, this file |
| **Simulator lab sheet 3** (post-midsem) | **data hazards: hazard detection unit, forwarding, load-use detection** | `--pipeline-forward`, 03-hazards-forwarding.md, this file |
| **Simulator lab sheet 4** | **branch prediction: not-taken, btfn, 1-bit, 2-bit** | `--predictor`, 04-branch-prediction.md, this file |
| **Simulator lab sheet 5** | **floating point: RV32F through the registry, fcsr** | `isa/rv32f.c`, `isa/zicsr.c`, 05-floating-point.md, this file |

The copy of sheet 2 we have mentions Tasks 4 (the hazard check), 5 (flushes)
and 6 (the `main.c`/Makefile edits) and an Appendix A with
`tests/sample3_hazards.s`, but their pages are blank. Everything they
specify that the sheet shows elsewhere (the policy, the figures, the
commands) is implemented and checked; `sample3_hazards.s` (18 instructions:
44 cycles, 19 stalls, 3 flushes) can be checked as soon as we have it.

## Simulator lab sheet 2, task by task

The sheet builds a separate `pipeline/` with its own structs. This
simulator's pipeline was built more generally (it also runs RV32M and RV32F
with multi-cycle units), so the names differ; the ideas map one to one.

| Sheet | Here |
|-------|------|
| `pipeline_cycle()` with `Pipeline nx = *p; ... *p = nx;` (snapshot, then commit) | `pipeline_cycle()` in `pipeline_stages.c`: stages read `p->cur` and write `p->next`, then `p->cur = p->next` |
| Latches `IFID`, `IDEX`, `EXMEM`, `MEMWB` | one type, `PipeSlot`, for all four: `p->cur.if_id`, `.id_ex`, `.ex_mem`, `.mem_wb` |
| `valid` | `PipeSlot.valid` (false = bubble) |
| `pc`, `raw`, `instr`, `handler` | `pc`, `raw`, `d` (the `DecodedInstr`), `h` (the registry entry) |
| `rs1_val`, `rs2_val` | `x.src1`, `x.src2` (in `ExecCtx`, read in ID) |
| `alu_result`, `store_val`, `wb_val` | `x.result` (the loaded value replaces it in MEM), `x.store_value` |
| `fault` (`PF_ILLEGAL`, `PF_FETCH`, `PF_MEM`) and `fault_addr` | `PipeSlot.fault` (a `Fault`: status `ILLEGAL_INSTRUCTION` or `MEM_FAULT`, address, message), raised only in WB |
| `cycles`, `retired`, `stalls`, `flushes` | `cpu->cycle_count`, `cpu->instret`, `stats.stalls[]` (by kind) and `stats.redirects` |
| `pipeline_init()`, `pipeline_run_batch()` | `pipeline_create()`, then the course's reference `run_batch()` (`ui/cli_display.c`) through the `SimEngine` of `machine.c` |

### Task 1 - control signals

The sheet's `control_decode()` switches on `h->format` to produce signals
that travel with the instruction. Here the registry entry the decoder
returns already holds the same information, and travels with the
instruction as `PipeSlot.h`:

| Signal | From the registry entry |
|--------|-------------------------|
| `reg_write` | `rd_class != REG_NONE` (`slot_writes()`; x0 never counts) |
| `wb_src` | `mem == MEM_LOAD`: memory; `ctrl` is `CTRL_JAL`/`CTRL_JALR`: pc + 4 (computed by the instruction's `compute`); else the ALU result |
| `mem_read`, `mem_write` | `mem == MEM_LOAD`, `mem == MEM_STORE` (width `mem_bytes`, `mem_signed`) |
| `is_branch`, `is_jump` | `ctrl == CTRL_BRANCH`, `ctrl == CTRL_JAL / CTRL_JALR` |
| `is_system` | `isa_is_serializing(h)` (`ecall`, `ebreak`, CSR instructions) |
| `uses_rs1`, `uses_rs2` | `rs1_class`, `rs2_class` (and `rs3_class` for fused FP) |

### Task 3 - the five stages

| Sheet | Here |
|-------|------|
| WB: a fault stops the machine; else write `rd`; `ecall` runs the registry's handler with `cpu->pc` set to its pc; `retired++` | `stage_wb()`: same, through `exec_commit()` / `exec_commit_serializing()` |
| MEM: loads by `funct3` with sign/zero extension, stores, `PF_MEM` on a bad address | `stage_mem()` and `exec_memory_access()` (`core/exec.c`, shared with the single-cycle model) |
| EX: branch compare, jumps link pc + 4 and redirect, `alu()` | `stage_ex()`: each instruction's `compute` function does the ALU, the comparison and the link; `resolve_control()` redirects |
| ID: decode, an unknown word becomes `PF_ILLEGAL` carried down, hazard check, read registers | `stage_id()`: hazard check, read registers. Decoding happens one stage earlier, in `stage_if()`, so IF can see branch targets (see 04-branch-prediction.md); a decode fault is still only carried |
| IF: fetch from `redirect_pc` during a flush, else the fetch pc; `PF_FETCH` | `stage_if()` |

### Tasks 4 and 5 - stalls and flushes

* **Naive 3-latch stalling:** `hazard_naive.c`. ID waits while a producer is
  in EX, MEM or WB; IF is frozen meanwhile (the sheet's "IF was not frozen"
  bug cannot happen: `stage_if` sees IF/ID still occupied).
* **Branches resolved in EX:** `resolve_control()`. `--pipeline` uses the
  `static-nt` predictor: nothing is predicted, so every taken branch and
  every jump flushes the instruction in ID, and IF fetches the target in
  that same cycle: 1 cycle per flush (`--mispredict-penalty 1`; sheet 4's
  pipeline pays 2, see below).
* **`ecall` at WB:** younger instructions keep moving behind it, as in the
  sheet (02-pipeline.md, "Serializing instructions").

### Task 6 - the command line

`./rvsim prog.s --pipeline` runs this sheet's pipeline in batch mode. The
sheet's reference run is plain `--batch`, the single-cycle model at the
time. Plain `--batch` is now the finished pipeline (forwarding, 2-bit
predictor), so the commands below spell the reference `--batch
--single-cycle`.

## The sheet's verification, here

```bash
# Step 1: the register files must match
./rvsim tests/sample1_sum_loop.s --batch --single-cycle > ref.txt
./rvsim tests/sample1_sum_loop.s --pipeline > pipe.txt
diff <(grep '^x' ref.txt) <(grep '^x' pipe.txt) && echo MATCH

# Step 2: the figures
./rvsim tests/sample1_sum_loop.s --pipeline | grep -E 'retired|stalls'
./rvsim tests/sample2_mem_and_branches.s --pipeline | grep -E 'retired|stalls'

# Step 3: cycle by cycle
./rvsim docs/examples/no_hazards.s --pipeline --trace
./rvsim docs/examples/no_hazards.s --pipeline --diagram
```

| Program | single-cycle | pipeline | retired | stalls | flushes | CPI |
|---------|--------------|----------|---------|--------|---------|-----|
| `sample1_sum_loop.s` | 53 | 108 | 53 | 40 | 11 | 2.038 |
| `sample2_mem_and_branches.s` | 13 | 26 | 13 | 8 | 1 | 2.000 |
| `docs/examples/no_hazards.s` (the sheet's ideal example, plus an exit) | 7 | 11 | 7 | 0 | 0 | 1.571 |

The first two rows are the sheet's table, exactly. `tests/check_cli.py`
(in `make check`) runs these commands and requires these numbers;
`tests/run_tests.py` does step 1 for every program under 18 pipeline
configurations, and checks the sheet's identity `cycles = retired + stalls +
flushes + 4` for each of them.

Where the 40 stalls and 11 flushes of `sample1` come from: in each of the 11
loop iterations the `beq` waits 3 cycles for the `addi t0` just before it
(33); the first loop `addi` waits 1 cycle for `addi t0, zero, 0` still in
WB; after the loop, `li gp, result` is `lui` + `addi` (3 stalls) and `sw a0,
0(gp)` waits 3 for the `addi`. That is 33 + 1 + 3 + 3 = 40. The ten `j loop`
and the one taken `beq` are the 11 flushes.

The sheet's common bugs are each caught by the tests here: a skipped
instruction, a wrong `retired`, a stale register or a wrong store value makes
the pipeline's state differ from the single-cycle model's, which
`run_tests.py` reports, and a fault raised in ID instead of WB fails nearly
every program (the words after the exit `ecall` are usually illegal).

### The appendix: single-cycle against pipelined

```bash
./rvsim tests/sample1_sum_loop.s --batch --single-cycle --stats  # 53 instructions, 53 cycles, CPI 1.000
./rvsim tests/sample1_sum_loop.s --pipeline   # 53 instructions, 108 cycles, CPI 2.038
./rvsim tests/sample1_sum_loop.s --batch --lab 5   # forwarding, 2bit: 59 cycles, CPI 1.113
```

In cycles the pipeline looks worse (108 against 53, 104% more), but its
clock is about five times faster, since each cycle does one stage instead
of a whole instruction. The sheet's appendix makes that comparison with a
non-pipelined machine taking 5 cycles per instruction: 5 instructions take
25 cycles there and 9 in an ideal pipeline (64% fewer). Forwarding and the
2-bit predictor (the next labs) bring `sample1` down to 59 cycles, CPI 1.11.

## Simulator lab sheet 3, task by task

Sheet 3 keeps sheet 2's stalling pipeline as `--pipeline` and adds
`--pipeline-forward`: the same pipeline (same branch policy) with a
forwarding unit and load-use detection. "The whole point of the lab is the
comparison between the two." It also fixes the summary line a pipeline run
prints at the end.

| Sheet | Here |
|-------|------|
| `hazard.h`: `HazardVerdict {stall, load_use}`, `hazard_check()` | `HazardDetector.check` (`hazard_interface.h`) returns a `StallKind`: `STALL_NONE`, `STALL_RAW`, `STALL_LOAD_USE`, ... (`load_use` is `STALL_LOAD_USE`) |
| `produces(valid, ctrl, rd, rs)`: valid latch, writes a register, not x0, same number | `slot_writes(slot, cls, reg)` (`pipeline_state.c`): valid and not faulted, not an `ecall`/CSR instruction (the sheet's `reg_write = 0` for `ecall`), `rd_class` matches (integer or FP), `rd != 0` for integer registers; used by `hazard_find_producer()` for every latch |
| `c->uses_rs1 ? d->rs1 : 0` (an unused source reads x0) | an unused source has `rs1_class == REG_NONE`, which never matches |
| Task 1, the stalling check over ID/EX, EX/MEM, MEM/WB | `naive_check()` in `hazard_naive.c` |
| The three stall actions: bubble into EX, IF/ID frozen, IF does not fetch | `stage_id()` leaves `next.id_ex` empty and copies the slot back into `next.if_id`; `stage_if()` sees IF/ID occupied and does not fetch |
| Task 2, `forward_operands()`: EX/MEM wins over MEM/WB | `forwarding_forward()` in `hazard_forwarding.c`, applied by `forward()` in `stage_ex()` |
| The four places that must use forwarded values: ALU operands, store data, branch comparison, `jalr` target | all four read `x.src1`/`x.src2` after `forward()` has replaced them, so none can be missed: the store value, the comparison and the `jalr` target are computed by the instruction's `compute` from the same operands |
| Task 3, load-use: a load in ID/EX and a consumer in ID | `forwarding_check()`: a producer in EX/MEM (our `next.ex_mem`, the instruction finishing EX this cycle) that is a load gives `STALL_LOAD_USE` |
| Task 4 counters `stalls`, `load_use_stalls`, `fwd_ex`, `fwd_mem`, `retired`, `flushes` | `stats.stalls[]` (by kind), `stats.fwd_ex`, `stats.fwd_mem`, `cpu->instret`, `stats.redirects` (flushes = redirects x the mispredict penalty), counted when an instruction commits |
| `int forwarding;` and `--pipeline-forward` | `--pipeline-forward` selects the forwarding `HazardDetector` (`main.c`) |

Distance 3 needs neither a stall nor a forwarding path with forwarding: WB
writes the register file before ID reads it in the same cycle (WB runs
first in `pipeline_cycle()`). With stalling only, the sheet still counts one
stall for it, because the 3-latch check includes MEM/WB.

### The sheet's verification, here

```bash
for f in tests/*.s; do
  ./rvsim $f --batch --single-cycle > ref.txt
  ./rvsim $f --pipeline         > stall.txt
  ./rvsim $f --pipeline-forward > fwd.txt
  diff <(grep '^x' ref.txt) <(grep '^x' stall.txt) &&
  diff <(grep '^x' ref.txt) <(grep '^x' fwd.txt) && echo "$f MATCH"
done
for f in tests/micro.s tests/sample1_sum_loop.s tests/sample2_mem_and_branches.s tests/sample4_data_hazards.s; do
  ./rvsim $f --pipeline | tail -1; ./rvsim $f --pipeline-forward | tail -1
done
```

`tests/micro.s` (section 4) and `tests/sample4_data_hazards.s` (appendix A)
are the sheet's programs, copied in with the registers the sheet expects.
The figures, exactly the sheet's tables:

| Program | Instructions | stall: cycles | stalls | flushes | CPI | forward: cycles | stalls | flushes | CPI | fwd EX/MEM | fwd MEM/WB | cycles saved |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `micro.s` | 5 | 15 | 6 | 0 | 3.000 | 9 | 0 | 0 | 1.800 | 2 | 1 | 40% |
| `sample1_sum_loop.s` | 53 | 108 | 40 | 11 | 2.038 | 68 | 0 | 11 | 1.283 | 13 | 11 | 37% |
| `sample2_mem_and_branches.s` | 13 | 26 | 8 | 1 | 2.000 | 18 | 0 | 1 | 1.385 | 2 | 2 | 31% |
| `sample4_data_hazards.s` | 29 | 69 | 35 | 1 | 2.379 | 36 | 2 | 1 | 1.241 | 9 | 7 | 48% |

`sample4`'s two remaining stalls are its two load-use pairs (`load_use=2`),
and it prints 36 with `gp = 0x78` in every mode. `tests/check_cli.py` (in
`make check`) requires each of these summary lines exactly, and the
identity `cycles = retired + stalls + flushes + 4` holds for all of them.

`micro.s` drawn by `--diagram`, the sheet's section 4 charts:

```
$ ./rvsim tests/micro.s --pipeline --diagram
                                  1   2   3   4   5   6   7   8   9   10  11  12  13  14  15
0000 addi t0, zero, 5             IF  ID  EX  MEM WB
0004 addi t1, t0, 10                  IF  ID  ID  ID  ID  EX  MEM WB
0008 add t2, t1, t0                                   IF  ID  ID  ID  ID  EX  MEM WB
000c addi a7, zero, 10                                                IF  ID  EX  MEM WB
0010 ecall                                                                IF  ID  EX  MEM WB

$ ./rvsim tests/micro.s --pipeline-forward --diagram
                                  1   2   3   4   5   6   7   8   9
0000 addi t0, zero, 5             IF  ID  EX  MEM WB
0004 addi t1, t0, 10                  IF  ID  EX  MEM WB
0008 add t2, t1, t0                       IF  ID  EX  MEM WB
000c addi a7, zero, 10                        IF  ID  EX  MEM WB
0010 ecall                                        IF  ID  EX  MEM WB
```

(The real charts also show the zero words fetched after the `ecall`.) In
cycle 4 the `addi t1` in EX takes `t0` from EX/MEM; in cycle 5 the `add`
takes `t1` from EX/MEM and `t0` from MEM/WB: `fwd_ex=2 fwd_mem=1`.

The appendix's own note ("stall 62 cycles with 27 stalls; forward 37 cycles
with 2 stalls and 19 forwards") disagrees with the sheet's table and with the
task 3 checkpoint (36 cycles), and 37 would break the identity (29 + 2 + 1 +
4 = 36), so it looks like a leftover from an earlier draft; the table is
what is matched. The sheet also mentions a twelve-program suite (H1-H12)
handed out with it, which we do not have.

## Simulator lab sheet 4, task by task

Sheet 4 keeps the pipeline and the hazard unit and adds a direction
predictor: `predict(pc, target)` in IF for every conditional branch,
`update(pc, target, taken)` in EX. IF pre-decodes each fetched word, which
stands for a branch target buffer that always hits, so a correctly
predicted taken branch and every `jal` cost nothing. A wrong guess is found
in EX and costs **2 cycles** (the instructions in IF and ID are squashed);
`jalr` is never predicted (no return-address stack), so it costs 2 cycles
every time.

| Sheet | Here |
|-------|------|
| `branch_predictor.h`: `BPState` (64-entry table), `bp_index(pc)` = pc[7:2], `BranchPredictor {name, description, reset, predict, update}` | `branch_predictor_interface.h`: `BranchPredictor {name, predict, update, destroy, state, sequential}`; `BP_INDEX(pc)` = pc[7:2], `BP_ENTRIES` = 64. Each predictor owns its table (`state`), so two can coexist; `create` is the sheet's `reset` |
| `branch_predictor.c`: the table of predictors, `bp_find()` | `branch_predictor.c`: `predictors[]`, `branch_predictor_create()` |
| Task 1, `bp_static.c`: `not-taken`, `btfn` (`target < pc`) | `branch_predictor_static.c`: `not-taken`, `btfn`, plus `static-nt` (no BTB at all: sheets 2 and 3) and `static-t` |
| Task 2, the 1-bit table, starting not taken | `branch_predictor_1bit.c` |
| Task 3, 2-bit saturating counters, starting at 1 (weakly not taken) | `branch_predictor_2bit.c` (we keep the sheet's choice: see "starting value" below) |
| `pipeline.c`: pre-decode in IF, the guess travels as `pred_next`, `update` and the flush in EX | `predict_next()` in `stage_if()` sets `PipeSlot.predicted_next`; `resolve_control()` in `stage_ex()` updates and redirects; the 2-cycle squash is in `stage_if()` (`late_redirect`) |
| `--predictor not-taken\|btfn\|1bit\|2bit` (default `2bit`), `--hazard stall` | the same options (`main.c`); `forward` is the default hazard unit |
| Task 4, the statistics block | `pipeline_print_stats()`: the sheet's block, with a `cycles` line added, then our details and sheet 3's summary line |

`predict` cannot change anything: it gets the predictor but only reads its
table, and only `update` (in EX, where `taken` is known) writes it. A branch
squashed before EX never trains the table.

### The sheet's verification, here

```bash
# Step 1: every predictor leaves the oracle's registers
for f in tests/*.s; do
  ./rvsim $f --batch --single-cycle > ref.txt
  for p in not-taken btfn 1bit 2bit; do
    ./rvsim $f --batch --predictor $p > got.txt
    diff <(grep '^x' ref.txt) <(grep '^x' got.txt) >/dev/null || echo "$f $p MISMATCH"
  done
done
# Step 2: the numbers
./rvsim tests/t1_counted_loop.s --batch --predictor btfn | sed -n '/^pipeline /,$p'
# the trace of section 4 (cycles 7-8: a mispredict; 11-13: a correct guess)
./rvsim tests/t1_counted_loop.s --batch --trace --predictor 2bit
```

The sheet's `make test` is `make check` here (our `make test` is still the
handout's smoke test). `tests/check_cli.py` requires every number below.

`t1_counted_loop.s` is the sheet's program. The other three were not handed
out with the sheet we have, so they are rebuilt from its description and
tables (`t2`: an inner loop of 3 run 4 times; `t3`: a forward branch that
alternates T N T N, with a `j` on the not-taken side; `t4`: a recursive sum
and a small function, 18 returns). Every figure of the sheet's two tables
comes out exactly:

| Program | Instrs | Lab 2 | not-taken | btfn | 1bit | 2bit | single-cycle |
|---|---|---|---|---|---|---|---|
| `t1_counted_loop.s` | 37 | 59 | 59 | **43** | 45 | 45 | 37 |
| `t2_nested_loops.s` | 52 | 78 | 78 | **66** | 76 | 70 | 52 |
| `t3_alternating.s` | 50 | 84 | 76 | **64** | 74 | 74 | 50 |
| `t4_calls.s` | 219 | 344 | 278 | 278 | 280 | 278 | 219 |
| total cycles | 358 | 565 | 491 | **451** | 475 | 467 | 358 |
| CPI | 1.000 | 1.578 | 1.372 | **1.260** | 1.327 | 1.305 | 1.000 |

| Program | Branches | not-taken | btfn | 1bit | 2bit | jal | jalr |
|---|---|---|---|---|---|---|---|
| `t1_counted_loop.s` | 10 | 9 | **1** | 2 | 2 | 0 | 0 |
| `t2_nested_loops.s` | 16 | 11 | **5** | 10 | 7 | 0 | 0 |
| `t3_alternating.s` | 16 | 11 | **5** | 10 | 10 | 4 | 0 |
| `t4_calls.s` | 20 | 2 | 2 | 3 | **2** | 33 | 18 |
| total | 62 | 33 | **13** | 25 | 21 | 37 | 18 |
| accuracy | | 46.8% | **79.0%** | 59.7% | 66.1% | | |

"Lab 2" is `--batch --predictor static-nt`: the same forwarding pipeline
with no prediction hardware, where every `jal` is also fixed in EX for 2
cycles. Every run satisfies both of the sheet's identities:

```
cycles    = retired + 4 + 2 x redirects + stalls
redirects = mispredicts + jalr        (static-nt: + jal)
```

### Where the cycles go (the report the sheet asks for)

Control loses 2 x redirects cycles; 2 x jalr of it is out of any direction
predictor's reach, and 2 x mispredicts is what a predictor can attack. The
floor is one miss per branch outcome no history can foresee.

| Program | Floor | not-taken | btfn | 1bit | 2bit |
|---|---|---|---|---|---|
| `t1` | 1 (the exit) | 9: guesses N, wrong on every taken | 1: at the floor | 2: one warm-up miss on the first iteration, then the exit | 2: the same warm-up miss, then the exit |
| `t2` | 5 (4 inner exits, 1 outer exit) | 11: wrong on all 8 inner and 3 outer takens | 5: at the floor | 10: misses every exit and every re-entry of the inner loop (8), plus the outer loop's warm-up and exit | 7: hysteresis keeps re-entries right; 2 warm-up misses on top of the 5 exits |
| `t3` | 1 + the alternating branch (4 if it is not learnt) | 11: the 4 alternating takens and 7 loop takens | 5: the 4 alternating takens (forward: guessed N) and the loop exit | 10: wrong on all 8 alternations, plus loop warm-up and exit | 10: the counter bounces between 1 and 2, so all 8 alternations miss, plus loop warm-up and exit |
| `t4` | 2 (the two forward branches taken once) | 2: at the floor | 2: at the floor | 3: `pick`'s branch goes N T N, and one bit misses both changes | 2: the counter only reaches 1 again, so the second N is right |

`t4` pays 36 of its 40 control cycles for its 18 returns, whatever the
predictor: only a return-address stack would help. And `jal` is free: on
`t4` that alone takes `not-taken` from 344 (Lab 2) to 278 cycles before any
prediction (2 x 33 = 66).

The three results the sheet asks about:
* **`t4` drops from 344 to 278 with `not-taken`:** the IF pre-decode makes
  the 33 `jal` free (66 cycles); the direction guess is the same as Lab 2's.
* **`btfn` wins overall** on these short programs: each dynamic predictor
  pays a warm-up miss per branch, and the programs are too short to earn it
  back. "Dynamic" is not the same as "better".
* **`2bit` beats `1bit` on `t2` (7 vs 10)** thanks to hysteresis on loop
  re-entry, and **ties on `t3` (10 vs 10)**: neither can represent an
  alternating pattern. That needs correlating history (other branches'
  outcomes), which is what `--predictor gshare` adds (global history XOR pc).

### Design decisions the sheet asks to defend

* **The 2-bit counters start at 1 (weakly not taken)**, as in the sheet's
  reference: a branch never seen is predicted not taken, which costs one
  extra miss on the first execution of every loop, but never sends fetch
  down a taken path on a guess. Starting at 2 would save `t1`'s warm-up miss
  (1 instead of 2) but make every first-time forward branch (`t3`, `t4`)
  miss instead. The 1-bit table starts at not taken for the same reason.
* **Aliasing:** 64 entries indexed by pc[7:2] means branches 256 bytes apart
  share an entry, with no tag, so one branch silently trains another.
  None of the four programs is long enough to alias (`t4`, the largest,
  spans 180 bytes), so this can only be reasoned about here.
* **Saturate, don't wrap:** the counter stops at 0 and 3; a wrapping
  counter would mispredict a perfectly regular loop every fourth iteration.
* **Threshold = the high bit:** `>= 2` predicts taken, so the top bit is the
  prediction and the bottom bit the confidence.

### Sheet 4 against sheets 2 and 3

Sheets 2 and 3 count 1 cycle per flush (their figures need it: `sample1`
has 11 flushes and 108 = 53 + 40 + 11 + 4), while sheet 4 counts 2 per
redirect and calls its "Lab 2" column the previous pipeline. Both are
kept: `--pipeline` and `--pipeline-forward` redirect IF in the same cycle
(`--mispredict-penalty 1`), and everything else uses sheet 4's 2-cycle
redirect, which is also the reference implementation's. Sheet 4's
`forwards` figure (12 on `t1`) does not match ours (23: forwarded operands,
`ecall`'s `a7` and `a0` included, as the reference counts them; every
`forwards` figure in the reference's goldens matches); the sheet does not
require it to match.

## Simulator lab sheet 5, task by task

Sheet 5 adds RV32F without touching the pipeline: handlers registered with
their encodings and operand metadata, and the decoder, assembler, hazard
unit and forwarding pick them up. Two things it fixes for the pipeline:
**every instruction spends one cycle in EX** (FP included), and **`fcsr` is
read and written in EX**, in program order, so it needs no forwarding and no
stall. Both are now the defaults here (the multi-cycle units are kept as
`--latency hp`).

| Sheet | Here |
|-------|------|
| `core/cpu_state.*`: `fregs[32]`, `fcsr`, `cpu_read_freg`/`cpu_write_freg`, `cpu_raise_fflags`, `cpu_frm` | `core/cpu_state.*`: `fregs`, `fcsr`, `cpu_read_freg`/`cpu_write_freg`; flags are ORed into `fcsr` by `exec_execute()` (`core/exec.c`) |
| `register_instruction_ex(handler, flags, rs2_sel)`: `IF_RD_FP`, `IF_RS1_FP`, `IF_RS2_FP`, `IF_RS3_FP`, `IF_HAS_RM`, `IF_RS2_FIXED` | `InstructionHandler` fields `rd_class`/`rs1_class`/`rs2_class`/`rs3_class = REG_FP`, `has_rm`, `match_rs2`/`rs2` (`core/isa_registry.h`) |
| unified register numbers (x1-x31 = 1-31, f0-f31 = 32-63) for the hazard unit | a register class next to each number: `slot_writes(slot, cls, reg)` and `hazard_find_producer()` compare (class, number), so an f register never matches an x register and f0 is ordinary |
| the third source `src3` and its forwarding select `fwd3` | `x.src3`, forwarded by `forward()` in `stage_ex()` like `src1`/`src2` |
| `isa/fp_helpers.c`: `f_of`/`bits_of`, `resolve_rm`, `host_mode`, `fflags_of`, `d2f`, `fp_arith` | `isa/rv32f.c` and `core/exec.c`: `exec_rounding_mode()` (= `resolve_rm`), host rounding through `<fenv.h>`, flags from `fetestexcept`, the RMM tie fix-up, canonical NaN |
| `isa/zicsr.c`, the six CSR instructions (given) | `isa/zicsr.c`, now `CsrFn` handlers that run in EX |
| Task 1: `flw`, `fsw`, sign injection, `fmv.x.w`/`fmv.w.x`, `fclass.s` | `isa/rv32f.c` |
| Task 2: `fadd.s` ... `fsqrt.s`, the four fused multiply-adds, five rounding modes | `isa/rv32f.c` |
| Task 3: `feq`/`flt`/`fle`, `fmin`/`fmax`, the four conversions | `isa/rv32f.c` |
| Task 4: the five sticky flags, `frflags`/`fsflags`/`frrm`/`fsrm` | flags accrue in EX; the pseudo-instructions are in the assembler |
| `--batch` decodes fcsr: `fcsr =0x00000001  (frm=0  flags: NX)` (the goldens' spacing) | `--fregs` (`print_f_registers()` in `app/console.c`): the reference `ui/` the evaluator uses prints no f registers |

### The sheet's verification, here

```bash
# Step 1: x registers, f registers and fcsr must match the oracle
for f in tests/*.s; do
  ./rvsim $f --batch --single-cycle > ref.txt
  ./rvsim $f --batch               > got.txt
  diff <(grep -E '^(x|f)' ref.txt) <(grep -E '^(x|f)' got.txt) >/dev/null \
     && echo "$f MATCH" || echo "$f MISMATCH"
done
# Step 2: the numbers, under both hazard units
./rvsim tests/t4_fp_program.s --batch                  # 159 cycles, prints 12000014141000
./rvsim tests/t4_fp_program.s --batch --hazard stall   # 228 cycles (the sheet's program: 261)
```

(With the pipeline, `grep '^f'` also catches the statistics lines
`forwards` and `flushes`, which differ by design; `tests/check_cli.py`
compares only the register and `fcsr` lines.)

The four programs were not handed out with the sheet, so they are rebuilt
from its description: `t1_fp_arith.s` (the arithmetic, with the sheet's
`flw` -> `fmul.s` load-use pair), `t2_conversions.s` (every rounding mode,
statically and through `frm`, the 1 + 2^-24 tie, saturation),
`t3_special_values.s` (the appendix's 19 cases, each flag isolated with
`frflags`/`fsflags`) and `t4_fp_program.s` (a dot product, Newton's method
for sqrt(2) and a Horner evaluation; prints `12000014141000`). They were
first tuned to reproduce the sheet's table under this simulator's earlier
rules (stalls waiting for WB, `ecall` reading its registers at WB). The
reference implementation's sample tests then showed its real rules, which
this simulator now follows (exactly, on all 41 golden runs), and under them
the rebuilt programs give different stall and forward counts: they are not
the sheet's programs, only programs with the same instruction mix. The
sheet's own programs would give the sheet's figures. With forwarding the
cycles still match; with stalling they do not:

| Program | Instrs | sheet, forward: cycles / stalls / forwards | here | sheet, stall: cycles / stalls | here |
|---|---|---|---|---|---|
| `t1_fp_arith.s` | 36 | 41 / 1 / 11 | 41 / 1 / 12 | 56 / 16 | 52 / 12 |
| `t2_conversions.s` | 109 | 113 / 0 / 47 | 113 / 0 / 48 | 167 / 54 | 144 / 31 |
| `t3_special_values.s` | 72 | 76 / 0 / 7 | 76 / 0 / 8 | 85 / 9 | 83 / 7 |
| `t4_fp_program.s` | 133 | 159 / 14 / 61 | 159 / 14 / 65 | 261 / 116 | 228 / 83 |

`tests/check_cli.py` checks that they run lab 5's pipeline under both
hazard units and match the oracle, register for register and in `fcsr`; the
timing that is checked exactly is the reference's, in `tests/reference/`.

`t4` also has 4 redirects (its two loops each miss on the first trip and the
exit under `2bit`): 133 + 4 + 2 x 4 + 14 = 159. The 15 stalls with
forwarding are all `flw` -> FP use (1 in `t1`, 14 in `t4`'s dot-product
loop). The sample tests' lab 5 programs (`tests/reference/lab5_fp/`) are
matched exactly, cycles, stalls, forwards and dump.

### The report questions, briefly

1. **The table:** the sample tests' lab 5 runs are matched exactly; the
   rebuilt sheet programs match with forwarding and differ with stalling
   (above), because they are not the sheet's programs.
2. **Why the pipeline needed no change:** operand metadata lives in the
   registry entry (which file each operand is in), so the hazard unit and
   forwarding compare (file, number) pairs without knowing what a float is;
   `flw`/`fsw` are ordinary loads and stores to the MEM stage; and the
   pipeline was already generic over the registry. The one thing added in
   advance for FP: the third source operand (`rs3`, forwarded like the other
   two) for the fused multiply-adds.
3. **Why `fcsr` needs no forwarding or stall:** it is read and written in
   EX, in program order, and anything in EX is certain to retire (branches
   resolve in EX). The f registers are written in WB, so a consumer in EX
   needs forwarding. If `fcsr` were written in WB, `frflags` in EX would
   miss the flags of the two instructions ahead of it: it would need
   forwarding from EX/MEM and MEM/WB, or a stall. (Our one addition: a fault
   in an older instruction restores `fcsr`, so faults stay precise.)
4. **`fcvt.w.s`:** 2.5 -> 2, 2, 2, 3, 3 (rne, rtz, rdn, rup, rmm); -2.5 -> -2,
   -2, -3, -2, -3; 3.5 -> 4, 3, 3, 4, 4. Under rne a tie goes to the even
   neighbour: 2 for 2.5, 4 for 3.5. `t2_conversions.s` checks all of them.
5. **UF:** it needs a result that is tiny *and* inexact. `min_subnormal *
   1.0` is exactly representable, so nothing is raised; `FLT_MIN * FLT_MIN`
   (2^-252) rounds to +0, so UF and NX.
6. **`fneg.s` vs `fadd.s` of an sNaN:** `fneg.s` is `fsgnjn.s`, a sign-bit
   operation that never looks at the value: 0xffa00000, no flag. `fadd.s` is
   arithmetic: an sNaN operand is invalid (NV) and the result is the
   canonical NaN 0x7fc00000.
7. **RARS deviations:** the four the sheet lists are in
   `tests/programs/README.md` too; the spec wins (assignment.md,
   assumption 22).
8. **Why forwarding matters more for FP:** Newton's and Horner's steps each
   consume the previous step's result immediately, so without forwarding
   almost every instruction waits 3 cycles: 261 cycles against 159.

## The reference implementation's tests

`tests/reference/` is the course's sample suite: `lab1_skeleton` to
`lab5_fp`, three programs each, with `# RUN:` lines (the options of each
run) and `expected/` holding the reference simulator's full output for
each run. All 41 runs come out byte for byte, and the lab 1 programs give
the published oracle cycle counts. What they showed that the sheets did
not say:

| The reference does | The sheets said or implied | Here |
|---|---|---|
| lab 2's pipeline has **no hazard handling** at all, and its programs keep producers three instructions from consumers | sheet 2: stall on every hazard ("3-latch") | `--hazard none` (`pipeline/hazard_none.c`); `--lab 2` |
| the stall unit waits while a producer is in EX or MEM, **not WB** (the register file is written in the first half of the cycle) | sheet 3: also WB (one more stall each) | `hazard_naive.c`; `--pipeline` keeps the sheets' rule |
| a redirect costs **2 cycles** in every lab | sheets 2 and 3: 1 | default; `--pipeline` keeps 1 |
| `ecall` **reads `a7` and `a0`** as source operands: they go through the hazard unit and forwarding (and count as forwards), and the handler uses the values read; with no hazard unit they can be stale | (not said) | `slot_sources()`, `exec_commit_ecall()` |
| lab 3 has **no predictor** (and no BTB: `jal` costs 2 too) | sheet 4's "Lab 2" column | `--lab 3` (`static-nt`) |
| one **statistics block per lab**: lab 2 `5-stage, no hazard handling` (retired, CPI, redirects, squashed); lab 3 adds the hazard unit, stalls, forwards; labs 4/5 add the predictor, branches, mispredicts, accuracy (`100.0%` with no branches), jal, jalr | sheet 4's block with comments | `pipeline_format_stats()`; `--stats` adds our details |
| the lab 5 goldens put the f registers **before** `pc`/`status`, header `------------------------- fp registers ----------------------------`, and `fcsr =0x00000001  (frm=0  flags: NX)` with two spaces; the evaluator's reference `ui/` prints no f registers at all | sheet 5's PDF showed single spaces | `--fregs` prints that block, after the dump |
| `la` is `lui` + `addi` (absolute) | (RARS: `auipc`) | visible only to a program that reads its own code, as `--hazard none` runs do |
| `squashed` counts only what redirects throw away | (not said) | a fault's drain is not counted |
| a misaligned pc after a wild `jalr` is fetched, not faulted | (not said) | already so |

**Each lab's own simulator.** Labs 2 and 3's reference simulators gave the
same options other meanings than the finished one (lab 2's pipeline has no
hazard handling, lab 3's no predictor), so their sample tests run here with
`--lab N` added. Without `--lab`, the simulator is the finished one, which
is what the final evaluation runs:

| `--lab` | Lab | Pipeline |
|---|---|---|
| (none), 4, 5 | the finished simulator | `--hazard` (default `forward`) and `--predictor` (default `2bit`), independent; full block |
| 3 | hazards and forwarding | `--hazard` as given, `static-nt`; lab 3's block |
| 2 | the pipeline | `none`, `static-nt`; lab 2's block |
| 1 | simulator basics | the single-cycle model |

## The course's evaluation

The final evaluation (`tests/evaluator/`, the student package as handed
out; the zip and how to make it are in `RUNNING.md`):

1. copies the submission, deletes build outputs, **replaces `ui/` with the
   course's reference `ui/`** and runs `make`;
2. runs `./rvsim prog.s --batch <options>` with the options of the program's
   `# RUN:` line (any `--hazard`/`--predictor` combination, or
   `--single-cycle`), stdin closed, 10 seconds at most;
3. grades `x1`-`x31` and `pc`, and the counters `cycles, retired, stalls,
   branches, mispredicts, jal, jalr, redirects, squashed` (not `forwards`,
   `CPI`, `accuracy`; with `--single-cycle` only `cycles`).

What that required here:

| The evaluator expects | Here |
|---|---|
| the reference `ui/` builds against `core/sim_engine.h`: a `SimEngine` (`name`, `cpu`, `mem`, `step()`, `stage_views()`, `format_stats()`) with `PipelineStageView` and `SIM_MAX_STAGES` | `core/sim_engine.h`; `machine_engine()` in `machine.c` builds one for either model |
| the reference `run_batch()` prints the dump, the engine's `format_stats()` the statistics | `ui/` is the reference `ui/` byte for byte; `pipeline_format_stats()` writes the block exactly; our own output (debugger, `--stats`, `--fregs`, `--diagram`, `--dump-mem`) lives in `app/console.c` |
| `--max-cycles N` stops after N clock cycles | as in the handout; the reference `run_batch()` compares `cycle_count` |
| the defaults `--hazard forward --predictor 2bit`, independent options | the finished simulator; `--lab N` only for the per-lab samples |

`tests/check_evaluator.py` (in `make check`) builds the repository with the
evaluator's own `prepare_and_build()` and grades the sample and all 42
gradable sample-test runs with its own `parse_dump()`: full marks on every
one.

## Differences from the sheets, and why

* **The final `pc`.** The sheet's IF uses `cpu->pc` as its fetch pc, so its
  pipeline ends with `pc` a few instructions ahead. Here `pc` is the next
  instruction to execute, exactly the single-cycle model's. (The sheet's
  step 1 compares only the `x` lines anyway.)
* **The file layout.** The sheets ask for `control.h/.c`, `hazard.h/.c`,
  `pipeline_state.h` and `pipeline.c`, and no changes outside `pipeline/`,
  `main.c` and the Makefile. This project is the finished simulator, so it extends `core/`,
  `isa/` and `assembler/` as well, adds `app/`, and keeps `ui/` exactly the
  course's reference `ui/` (the evaluator replaces it anyway).
* **Wider instruction set.** The sheets need RV32I only; this pipeline runs
  RV32M, RV32F and the CSR instructions too, so its hazard unit also knows
  FP registers, multi-cycle units (structural and WAW hazards) and CSR
  serialization. For RV32I programs those never fire.
* **An `ecall`'s result.** The sheets' `ecall` writes no register as far as
  the hazard unit knows (`reg_write = 0`), so an instruction reading `a0`
  right after a read-int `ecall` would read the old value there. Here it
  waits for an `ecall` that writes `a0` or `fa0` (the read services, sbrk)
  to commit; a print `ecall` makes nothing wait. The sheets' programs never do this, so
  the figures are unaffected.
