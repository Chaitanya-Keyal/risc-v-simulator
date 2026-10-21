# The labs - what each sheet asks and where it is in this code

## In short

The course's labs build this simulator one piece at a time on the handout
`riscv_sim_base`. Simulator lab sheet 2 (week 7) is the pipeline, and its
reference figures are reproduced exactly:

```
$ ./rvsim tests/sample1_sum_loop.s --pipeline
...
instructions retired = 53   cycles = 108   CPI = 2.038
stalls = 40   flushes = 11
```

The later labs (hazard detection and forwarding, a branch predictor, an FP
unit) are already here as options: `--hazard forwarding`, `--bp NAME` and
RV32F with multi-cycle FP units. When their sheets arrive, the defaults may
need to follow them the way they now follow sheet 2.

## Where the labs are

| Sheet | Topic | Here |
|-------|-------|------|
| Lab sheets 1-3 | MIPS on MARS: basics, floating point, functions, recursion, `sbrk` | (assembly practice) |
| Lab sheet 4 | RISC-V on RARS: RV32IMF programs, input, `sbrk` | the assembler and syscalls accept these programs |
| Lab sheet 5 | RARS MMIO and bitmap display | not modelled (assignment.md, assumption 9) |
| Simulator lab sheet 1 | simulator basics (the handout) | 01-simulator-basics.md |
| **Simulator lab sheet 2** (W7) | **a five-stage pipeline: naive stalling, branches resolved in EX** | 02-pipeline.md, this file |
| next: hazards and forwarding | a forwarding unit | `--hazard forwarding`, 03-hazards-forwarding.md |
| next: branch prediction | a predictor | `--bp static-t, btfn, 1bit, 2bit, gshare`, 04-branch-prediction.md |
| next: FP unit | floating point | RV32F and the FP units, 05-floating-point.md |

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
| `cycles`, `retired`, `stalls`, `flushes` | `cpu->cycle_count`, `cpu->instret`, `stats.stalls[]` (by kind) and `stats.flushes` |
| `pipeline_init()`, `pipeline_run_batch()` | `pipeline_create()`, `run_batch()` (`ui/cli_display.c`) |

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
* **Branches resolved in EX:** `resolve_control()`. With `--bp static-nt`
  (the default) nothing is predicted, so every taken branch and every jump
  flushes the instruction in ID, and IF fetches the target in that same
  cycle: 1 cycle per flush.
* **`ecall` at WB:** younger instructions keep moving behind it, as in the
  sheet (02-pipeline.md, "Serializing instructions").

### Task 6 - the command line

`./rvsim prog.s --batch` is the single-cycle reference (byte-for-byte the
handout's output), and `./rvsim prog.s --pipeline` runs the pipeline in batch
mode, so the sheet's commands work as written.

## The sheet's verification, here

```bash
# Step 1: the register files must match
./rvsim tests/sample1_sum_loop.s --batch    > ref.txt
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
`tests/run_tests.py` does step 1 for every program under 14 pipeline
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
./rvsim tests/sample1_sum_loop.s --batch --stats   # 53 instructions, 53 cycles, CPI 1.000
./rvsim tests/sample1_sum_loop.s --pipeline        # 53 instructions, 108 cycles, CPI 2.038
./rvsim tests/sample1_sum_loop.s --pipeline --hazard forwarding --bp 2bit   # 58 cycles, CPI 1.094
```

In cycles the pipeline looks worse (108 against 53, 104% more), but its
clock is about five times faster, since each cycle does one stage instead
of a whole instruction. The sheet's appendix makes that comparison with a
non-pipelined machine taking 5 cycles per instruction: 5 instructions take
25 cycles there and 9 in an ideal pipeline (64% fewer). Forwarding and a
predictor (the next labs) bring `sample1` down to 58 cycles, CPI 1.09.

## Differences from the sheet, and why

* **The final `pc`.** The sheet's IF uses `cpu->pc` as its fetch pc, so its
  pipeline ends with `pc` a few instructions ahead. Here `pc` is the next
  instruction to execute, exactly the single-cycle model's. (The sheet's
  step 1 compares only the `x` lines anyway.)
* **The file layout.** The sheet asks for `control.h/.c`, `pipeline_state.h`
  and `pipeline.c`, and no changes outside `pipeline/`, `main.c` and the
  Makefile. This project is the finished simulator, so it extends `core/`,
  `isa/`, `assembler/` and `ui/` as well, while keeping the handout's
  single-cycle output byte for byte.
* **Wider instruction set.** The sheet needs RV32I only; this pipeline runs
  RV32M, RV32F and the CSR instructions too.
