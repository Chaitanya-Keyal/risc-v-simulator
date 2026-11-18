# Making changes on the spot

After editing, run `make` (only changed files rebuild) and `make check` (all
programs, all configurations, and the course's evaluator). Never edit `ui/`:
it is the course's reference `ui/`, which the evaluator puts in place of
ours, so a change there is lost (and `check_evaluator.py` fails). A change that alters timing only must keep
`make check` green; a change that alters results needs the affected test
expectations updated too.

## ISA and syscalls

| Change | Where |
|--------|-------|
| add an instruction | a row in the table of the right `isa/*.c` file plus a `compute` function (pure: read `x->src1..3`, `x->imm`, `x->pc`; write `x->result`, or `addr`/`store_value`, or `taken`/`target`). The assembler, disassembler and both models pick it up. |
| add an instruction that also reads or writes a CSR | give the entry a `csr` function (`CsrFn`: `bool f(CPUState*, const DecodedInstr*, ExecCtx*)`, as in `isa/zicsr.c`); it runs in EX like `compute`, its operand forwarded, rd's value in `x->result`; return false for an illegal access |
| add an instruction that needs the whole machine | give the entry an `execute` function instead (`void f(CPUState*, Memory*, DecodedInstr*)`); it becomes serializing (runs at WB, like `ecall`) |
| add an extension | a new `isa/rv32x.c` with `register_rv32x()`, a call in `main.c` next to `register_rv32f()`, the file in `SRCS` in the Makefile |
| change which unit an instruction uses | `.unit = UNIT_...` in its table row |
| add a syscall | a `case` in `syscall_ecall()`, `isa/syscalls.c` |
| make `ebreak` pause instead of halting | `exec_ebreak()` in `isa/rv32i_base.c` (and the debugger's `run_to_breakpoint()` in `app/console.c`) |
| add a CSR | `csr_names[]`, `csr_read()`, `csr_write()` in `core/csr.c` |
| change what `fcvt.w.s` does on overflow | `fp_to_int()` in `isa/rv32f.c` |

## Assembler

| Change | Where |
|--------|-------|
| add a pseudo-instruction | a `p_...` function and a row in `pseudos[]`, `assembler/asm_instr.c`. Its size may depend on the operand text, never on a value that can change between passes. |
| make `li` one instruction for a small constant (RARS's `addi rd, x0, imm`) | `p_li()` in `asm_instr.c`: evaluate the operand with `asm_eval()` (an `ExprValue`) and, when it is not a label (`!uses_label`), already known (`!unresolved`) and within -2048..2047, emit only `addi rd, x0, value`; otherwise keep `lui` + `addi`. The size then depends only on values pass 1 has settled, so both passes agree. Cycle counts and code addresses after a small `li` change, and with them the notes' figures for `tests/programs/` |
| add a directive | a `d_...` function and a row in `directives[]`, `assembler/assembler.c` |
| make `.align n` mean 2^n | `d_align()` |
| auto-align `.word` like RARS | `d_integer()`: call `align_to()` first |
| another entry symbol | the entry-point block at the end of `assemble_file()` |
| align instructions to 4 bytes instead of 2 | `asm_align_code()` and `code_label()` in `assembler.c` (`% 2` becomes `% 4`); code after data of size 2 mod 4 then moves away from the handout's addresses |
| require commas between operands again | remove the `split_spaces()` call in `asm_instruction()` |
| make `la` pc-relative again (`auipc` + `addi`, as RARS) | `p_la()` in `asm_instr.c`: emit `auipc` with the distance from the location counter instead of `lui` with the absolute address (the instruction words then differ from the reference's) |
| make `.eqv` a numeric symbol like `.equ` | in `assemble_line()` (`assembler.c`) drop the `expand_eqvs()` step and the early `d_eqv()` call, and add `{".eqv", d_equ}` to `directives[]` |
| reject out-of-range immediates instead of warning | `check_immediate()` in `asm_instr.c`: make it return an `int` status (`asm_error(...)` instead of `asm_warn(...)`) and `TRY()` it in `emit()` |

## Machine and memory

| Change | Where |
|--------|-------|
| start `sp` at the top of main memory | after `cpu_reset()` in `main.c`: `cpu.regs[2] = mem.size` (the register dump changes) |
| a bigger or moved stack segment | `STACK_SEGMENT_SIZE` in `core/memory.h`, `locate()` in `core/memory.c` |
| fault on misaligned loads/stores | `exec_memory_access()` in `core/exec.c`: check `x->addr % mem_bytes` and return an error |
| default memory size or cycle limit | `DEFAULT_MEM_SIZE`, `DEFAULT_MAX_CYCLES` in `main.c` |
| make `--max-cycles` count instructions (every model stopping in the same state) | not in batch mode: the loop is the reference `ui/`'s `run_batch()`, which compares `cpu->cycle_count`. In the pipeline it would need an issue limit: count instructions leaving ID in `stage_id()`, hold the next one in ID (`hold_reason()` in `pipeline_stages.c`, as for a breakpoint) once N have left, and stop when `pipeline_stopped()` |
| another default model, hazard unit, predictor or penalty | the base is `pipeline_default_config()` in `pipeline/pipeline_state.c` (`forward` / `2bit` / `late_redirect = true`; the evaluator expects these defaults) and `o->model` in `parse_args()`; what `--lab N` sets is `apply_lab()` in `main.c` (model, `none` for lab 2, `static-nt` for labs 2 and 3, the statistics block); what `--pipeline` and `--pipeline-forward` imply is the `lab_hazard` block at the end of `parse_args()` |
| make `--pipeline` start the debugger instead of a batch run | the `--pipeline` branch of `parse_args()`: drop `o->batch = true` (the lab sheet's `--pipeline > pipe.txt` would then wait for input) |

## Pipeline

| Change | Where |
|--------|-------|
| a different latency | `functional_units_default()` in `pipeline/functional_units.c` (1 each, lab sheet 5), `functional_units_hp()` (what `--latency hp` sets), or `--latency unit=N` (1-32) |
| multi-cycle units by default | make `functional_units_default()` set H&P's 4/7/25 (lab sheet 5's 1-cycle figures then need `--latency fpadd=1,mul=1,div=1`) |
| a pipelined divider | `pipelined = true` for `div` in `functional_units_default()` |
| a new functional unit | `FuncUnit` in `core/isa_registry.h`, a row in `functional_units_default()`, `.unit` in the table rows |
| resolve branches in ID (1-cycle penalty) | call `resolve_control()` from `stage_id` after reading the operands; stall a branch in ID whose operands are not ready, forwarding into ID |
| resolve branches in MEM (3-cycle penalty) | move `resolve_control()` into `stage_mem`, and also squash `cur.id_ex` on a redirect |
| stop fetching after `ecall` | `stage_if`: set `fetch_blocked` after fetching a serializing instruction |
| the 1-cycle redirect (IF fetches the target in the same cycle) as the default | `late_redirect = false` in `pipeline_default_config()`, or `--mispredict-penalty 1`; the late (2-cycle) redirect is the `late` case in `stage_if()` |
| make `ecall` serialize (nothing younger starts until it commits) | `hazard_check_common()`: return `STALL_SERIALIZE` while `ecall_pending()`, not only for readers of `a0`/`fa0` |
| make `ecall` read `a7` and `a0` at WB again (lab sheets 2 and 3), not as source operands | the `!p->lab_sheets_2_3` tests in `slot_sources()` (`pipeline_state.c`), `stage_id()` and `stage_wb()` (`pipeline_stages.c`); `--pipeline*` already do it |
| count what a fault drains in `squashed` | `squash_younger()` in `pipeline_stages.c`: `p->stats.squashed++` for each slot it invalidates (the reference counts only redirects) |
| make CSR instructions serializing again (run at commit) | give the `zicsr.c` entries `execute` functions instead of `csr`; then `fcsr` must also be written at commit (flags ORed in `exec_commit()`, not `exec_execute()`) and nothing younger may issue while one is in flight, since `frm` is read in ID |
| accrue FP flags at commit (WB) instead of EX | move the `cpu->fcsr \|= x->fflags` line from `exec_execute()` to `exec_commit()`; a CSR read in EX then needs a stall until older FP instructions have committed, and `rollback_fcsr()` becomes unnecessary |
| a bigger `--diagram` | `DIAGRAM_ROWS`, `DIAGRAM_CYCLES` in `pipeline/pipeline_state.h` |
| change the watchdog | `WATCHDOG_CYCLES` in `pipeline/pipeline_stages.c` |

## Hazards and forwarding

| Change | Where |
|--------|-------|
| remove the MEM/WB forwarding path | `forwarding_forward()`: drop the `wb` line; `forwarding_check()`: stall on `PRODUCER_MEM_WB` |
| count a new kind of stall | a new `StallKind` in `hazard_interface.h`, its name in `stall_kind_name()`; it is printed automatically |
| a hazard statistic (say, stalls caused by FP producers) | in `stage_id()` where `p->pending_stalls[why]++`, using the producer from `hazard_find_producer()`: keep it in the `PipeSlot`, add it to a new `PipelineStats` counter in `count_commit()` (so only committed instructions count) and print it in `pipeline_print_stats()` |
| see what goes wrong without WAW checks | delete the WAW loop in `hazard_check_units()`; `tests/programs/hazards/long_latency.s` fails |
| make `stall` wait for a producer in WB too (lab sheets' 3-latch stalling, always) | `naive_check()` in `hazard_naive.c`: drop `p->lab_sheets_2_3 &&` (the reference goldens then fail) |
| another hazard unit | a new `hazard_*.c` defining a `HazardDetector` (`hazard_none.c` is the smallest example), listed in `hazard_detector_find()` and the Makefile |

## Branch prediction

| Change | Where |
|--------|-------|
| add a predictor | a new `branch_predictor_*.c` with a constructor, a row in `predictors[]` in `branch_predictor.c`, the name in `BRANCH_PREDICTOR_NAMES`, the file in the Makefile |
| change the table size / history length | `BP_INDEX_BITS` in `branch_predictor_interface.h` (6: 64 entries, pc[7:2]) |
| `btfn` with a branch to itself counted as backward | `predict_btfn()` in `branch_predictor_static.c`: `target <= pc` (lab sheet 4 says `<`) |
| 2-bit counters start strongly not taken / weakly taken | the `= 1` initialisation in `bp_two_bit_create()` and `bp_gshare_create()` |
| a 3-bit counter | copy `branch_predictor_2bit.c`, saturate at 7, predict taken from 4 |
| return address stack for `ret` | `predict_next()` in `pipeline_stages.c`: push pc + 4 on calls, pop on `jalr x0, 0(ra)` |
| per-branch statistics | count by pc in `count_commit()` (committed branches only; `s->mispredicted` says if it redirected), print in `pipeline_print_stats()` |

## Output

| Change | Where |
|--------|-------|
| always print the FP registers | `console_batch_extras()` in `app/console.c`: drop the `opts->fregs` test (they then come after the dump, which the reference `ui/` prints) |
| print statistics in the single-cycle model by default | `machine_engine()` in `machine.c` gives it no `format_stats`, so the reference `ui/` prints none; `console_batch_extras()` prints its two-line block with `--stats` |
| change the pipeline statistics block | `pipeline_format_stats()` in `pipeline/pipeline_state.c` (the reference's block for `p->stats_style`: `STATS_LAB2`, `STATS_LAB3`, `STATS_FULL`; `evaluate.py` grades its counters, so the names and the `name = value` form must stay); the `--stats` details and lab sheet 3's `pipeline:` line are `pipeline_print_details()`. The goldens in `tests/reference/`, `tests/check_cli.py`, `tests/run_tests.py` and `tests/check_evaluator.py` parse them |
| change what the `--trace` line shows | the line is printed by the reference `ui/` (`print_stage_line()`); what each stage holds comes from `pipeline_stage_views()` in `pipeline/pipeline_state.c` (the single-cycle model's one `PC` view from `engine_stage_views()` in `machine.c`) |
| show stall/squash notes per cycle | the debugger's `step` prints them (`pipeline_print_state()` in `pipeline/pipeline_state.c`); `--diagram` is `pipeline/pipeline_diagram.c` |
| change the register dump layout | `print_registers()` is the reference `ui/`'s (not ours to change, and graders parse it); the f registers are `print_f_registers()` in `app/console.c` |
| another debugger command | the `if` chain in `console_repl()` in `app/console.c` |
