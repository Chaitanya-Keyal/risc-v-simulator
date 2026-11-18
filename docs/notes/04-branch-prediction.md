# Branch prediction - guessing the next pc

## In short

A branch's outcome is known only in EX, two stages after IF has fetched
past it. The pipeline does not wait: IF guesses, and if EX finds the guess
wrong, the two younger instructions (in ID and IF) are thrown away and IF
fetches the right one in the next cycle: **2 cycles per mispredict**
(simulator lab sheet 4). IF pre-decodes each fetched word, which stands for
a branch target buffer that always hits: the target of a branch or `jal` is
known at fetch, so only the **direction** of conditional branches is
guessed, a correctly predicted taken branch costs nothing, and `jal` is
free. `jalr` (including `ret`) is never predicted: it costs 2 cycles every
time.

Lab sheet 4's four predictors are `not-taken`, `btfn` (backward taken,
forward not taken), `1bit` and `2bit` (the default of labs 4 and 5). Three
more are kept for comparison: `static-nt` (no prediction hardware at all: no
BTB, so `jal` is also fixed in EX, the pipeline of labs 2 and 3), `static-t`
and `gshare` (global history, the "next predictor up" of the sheet's last
section). `./rvsim prog.s --batch --predictor NAME` runs the `forward` pipeline
with that predictor; plain `--batch` is lab sheet 4's `forward`/`2bit`
pipeline (the defaults). Only `--lab 2` and `--lab 3`, for those labs'
sample tests, switch to `static-nt`.

## When the pipeline predicts and when it learns

| Step | Where | What |
|------|-------|------|
| predict | `predict_next()` in `stage_if` | for a conditional branch, call `predictor->predict(pc, target)`; fetch the target if it says taken, else pc + 4. `jal` goes to its target, except with `static-nt` (`predictor->sequential`: no BTB), where it goes to pc + 4; `jalr` to pc + 4 |
| carry | `PipeSlot.predicted_next`, `PipeSlot.prediction` | the guess travels down the pipe with the branch (the sheet's `pred_next`) |
| resolve | `resolve_control()` in `stage_ex` | real next pc = target if taken, else pc + 4; compare with `predicted_next` |
| learn | same place | `predictor->update(pc, target, taken, prediction)` for every conditional branch that reaches EX |
| recover | `p->redirect`, `stage_id`, `stage_if` | ID squashes its instruction; IF squashes what it fetches this cycle and fetches the right address next cycle (`late_redirect`) |
| count | `count_commit()` in `stage_wb` | branches, mispredicts, `jal`, `jalr`, redirects and squashes count when the branch commits, so nothing fetched after the exit `ecall` counts |

A branch that is itself squashed (fetched down a wrong path) never reaches
EX, so it never trains the predictor.

The sheet's trace of `t1_counted_loop.s` shows both cases
(`./rvsim tests/t1_counted_loop.s --batch --trace --predictor 2bit`):

```
[cycle     7] IF 0x00000018 | ID 0x00000014 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008
[cycle     8] IF 0x00000008 | ID ---------- | EX ---------- | MEM 0x00000010 | WB 0x0000000c
...
[cycle    11] IF 0x00000008 | ID 0x00000010 | EX 0x0000000c | MEM 0x00000008 | WB ----------
[cycle    12] IF 0x0000000c | ID 0x00000008 | EX 0x00000010 | MEM 0x0000000c | WB 0x00000008
[cycle    13] IF 0x00000010 | ID 0x0000000c | EX 0x00000008 | MEM 0x00000010 | WB 0x0000000c
```

In cycle 7 the `bne` (0x10) is in EX, and IF and ID hold the fall-through
path, because the counter still said weakly not taken: both are squashed,
and two bubbles follow. (The trace line does not say "squashed"; `--diagram`
does, in the rows of 0x14 and 0x18, and so does the debugger's `step`.) By cycle 11 `update` has pushed the counter to
taken: IF walks 0x08, 0x0c, 0x10, 0x08 with no bubble anywhere.

**Lab sheets 2 and 3** counted 1 cycle per flush: there, IF fetches the
target in the same cycle EX resolves the branch. `--pipeline` and
`--pipeline-forward` keep that (`--mispredict-penalty 1`), so their
figures still hold; everything else uses the 2-cycle redirect.

### The statistics and the two identities

```
$ ./rvsim tests/t4_calls.s --batch
...
status = ECALL_EXIT   cycles = 278
pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
retired         = 219
CPI             = 1.269
stalls          = 15
forwards        = 53
branches        = 20
mispredicts     = 2
accuracy        = 90.0%
jal             = 33
jalr            = 18
redirects       = 20
squashed        = 40
```

`branches` are the conditional branches executed, `mispredicts` those whose
guess was wrong, `jal` are redirected in IF (free), every `jalr` costs 2
cycles, and `squashed` counts the instructions redirects threw away (2 per
redirect). The block is the reference implementation's, line for line, so
the cycles are only on the status line; `--stats` adds the first identity
(`cycles          = 278 = retired + 4 + 2 x redirects + stalls`):

```
cycles    = retired + 4 + 2 x redirects + stalls
redirects = mispredicts + jalr               (static-nt: + jal)
```

A predictor can only shrink the mispredict term. `tests/run_tests.py`
checks the first identity on every run.

## The interface

Lab sheet 4's interface (`branch_predictor.h`) is a `BPState` (a 64-entry
`uint8_t` table owned by the pipeline) and `{name, description, reset,
predict(const BPState*, pc, target), update(BPState*, pc, target, taken)}`.
Ours, `pipeline/branch_predictor_interface.h`, has the same idea with the
table inside the predictor:

```c
typedef struct {
    bool taken;
    uint32_t meta; /* predictor-private, handed back to update() */
} BranchPrediction;

struct BranchPredictor {
    const char* name;
    BranchPrediction (*predict)(BranchPredictor* bp, uint32_t pc, uint32_t target);
    void (*update)(BranchPredictor* bp, uint32_t pc, uint32_t target,
                   bool taken, BranchPrediction prediction);
    void (*destroy)(BranchPredictor* bp);
    void* state;     /* the predictor's tables */
    bool sequential; /* no BTB: fetch always continues at pc + 4 */
};
```

| Sheet | Here |
|---|---|
| `reset(s)` | the constructor (`bp_two_bit_create()`, ...) fills the table |
| `predict(const BPState*, ...)`: reads, never writes | `predict` only reads `state` |
| `update` in EX | `update`, called from `resolve_control()` |
| the table belongs to the pipeline, no `static` variables | each predictor allocates its own `state`, no `static` variables, so two can coexist |
| `bp_find(name)` | `branch_predictor_create(name)` in `branch_predictor.c` |

`meta` exists for gshare: it hands the table index it used back to
`update`. Tables have `BP_ENTRIES` = 64 entries indexed by `BP_INDEX(pc)` =
pc bits [7:2] (bits 1:0 are always 0), as in the sheet.

## The predictors

| Name | File | Rule | Learns |
|------|------|------|--------|
| `not-taken` | `branch_predictor_static.c` | never taken (`jal` still free) | no |
| `btfn` | `branch_predictor_static.c` | taken if the target is backwards (`target < pc`): loops go back, ifs go forward | no |
| `1bit` | `branch_predictor_1bit.c` | repeat the branch's last outcome (one bit per entry, starts not taken) | yes |
| `2bit` | `branch_predictor_2bit.c` | 2-bit saturating counter per entry, taken if 2 or 3 (starts at 1); **the default** (labs 4 and 5) | yes |
| `static-nt` | `branch_predictor_static.c` | never taken, and no BTB: `jal` is fixed in EX too (labs 2 and 3) | no |
| `static-t` | `branch_predictor_static.c` | always taken | no |
| `gshare` | `branch_predictor_gshare.c` | 2-bit counters indexed by pc XOR the last 6 outcomes | yes |

### 1-bit

A loop branch is taken every time except the last. The 1-bit predictor
mispredicts the exit (it remembers "taken") and then the first iteration of
the next run of the loop (it remembers "not taken"): 2 misses per loop run.
A branch that alternates T, N, T, N is mispredicted every time.

### 2-bit saturating counter

```
        taken         taken         taken
   0 ---------> 1 ---------> 2 ---------> 3       predict taken in 2 and 3
     <---------   <---------   <---------
     not taken     not taken     not taken        (0 and 3 saturate)
```

It takes two wrong guesses in a row to flip a prediction, so a loop branch
costs only the exit miss. Counters start at 1 (weakly not taken), so the
first execution of a loop branch is also a miss. Three details matter:
saturate, don't wrap (a counter rolling over from 3 to 0 would miss every
fourth iteration of a regular loop); the threshold is the high bit (`>= 2`:
top bit = prediction, bottom bit = confidence); and the starting value is a
choice. Starting at 2 would save every loop's warm-up miss but make every
first-time forward branch miss; we keep the sheet's 1, so a branch never
seen is never predicted taken.

### gshare

```c
index = (BP_INDEX(pc) ^ history) & (BP_ENTRIES - 1);   /* predict */
...
counter[prediction.meta] += taken ? 1 : -1 (saturating);   /* update */
history = ((history << 1) | taken) & (BP_ENTRIES - 1);
```

`history` holds the outcomes of the last 6 branches resolved (as many bits
as the table index), so one branch
uses a different counter depending on the path that led to it. That learns
patterns (T, N, T, N; every third time) and correlations (branch B repeats
what branch A just did) that a per-branch counter cannot. History is updated
at resolve, not at fetch, so `update()` must train the same counter that
`predict()` read; the index travels with the branch in `meta`.

## Measured

Accuracy (correct / conditional branches) and CPI, lab sheet 4's pipeline
(forwarding, 2-cycle mispredicts, the default 1-cycle EX units:
`./rvsim prog.s --batch --predictor NAME`, the defaults but the predictor):

| program | branches | not-taken | btfn | 1bit | 2bit | static-nt | static-t | gshare |
|---|---|---|---|---|---|---|---|---|
| `correlated.s` | 1200 | 41.8% / 1.54 | 58.2% / 1.39 | 16.6% / 1.77 | 24.8% / 1.69 | 41.8% / 1.54 | 58.2% / 1.39 | 90.2% / 1.09 |
| `early_exit.s` | 60 | 50.0% / 1.35 | 81.7% / 1.19 | 70.0% / 1.25 | 73.3% / 1.23 | 50.0% / 1.39 | 50.0% / 1.35 | 55.0% / 1.33 |
| `nested_loops.s` | 360 | 37.8% / 1.29 | 62.2% / 1.17 | 24.7% / 1.35 | 61.4% / 1.18 | 37.8% / 1.29 | 62.2% / 1.17 | 90.3% / 1.05 |
| `patterns.s` | 500 | 28.6% / 1.49 | 48.2% / 1.36 | 43.2% / 1.39 | 60.4% / 1.28 | 28.6% / 1.56 | 71.4% / 1.20 | 75.6% / 1.17 |
| `bubble_sort.s` | 128 | 39.1% / 1.41 | 71.9% / 1.25 | 64.8% / 1.28 | 73.4% / 1.24 | 39.1% / 1.41 | 60.9% / 1.30 | 69.5% / 1.26 |
| `insertion_sort.s` | 57 | 64.9% / 1.21 | 84.2% / 1.14 | 70.2% / 1.19 | 80.7% / 1.15 | 64.9% / 1.31 | 35.1% / 1.32 | 61.4% / 1.22 |
| `binary_search.s` | 78 | 78.2% / 1.25 | 78.2% / 1.25 | 79.5% / 1.24 | 83.3% / 1.22 | 78.2% / 1.43 | 21.8% / 1.53 | 82.1% / 1.23 |
| `sieve.s` | 315 | 13.3% / 1.63 | 73.7% / 1.26 | 80.0% / 1.23 | 88.3% / 1.18 | 13.3% / 1.64 | 86.7% / 1.19 | 79.4% / 1.23 |
| `collatz.s` | 555 | 58.7% / 1.32 | 82.5% / 1.15 | 65.8% / 1.27 | 81.4% / 1.16 | 58.7% / 1.54 | 41.3% / 1.45 | 76.6% / 1.19 |
| `gcd.s` | 43 | 60.5% / 1.37 | 60.5% / 1.37 | 74.4% / 1.27 | 76.7% / 1.26 | 60.5% / 1.78 | 39.5% / 1.50 | 58.1% / 1.38 |
| `matmul_int.s` | 100 | 22.0% / 1.20 | 78.0% / 1.11 | 56.0% / 1.15 | 74.0% / 1.11 | 22.0% / 1.20 | 78.0% / 1.11 | 74.0% / 1.11 |
| `fibonacci.s` | 2150 | 50.0% / 1.34 | 50.0% / 1.34 | 61.8% / 1.33 | 50.0% / 1.34 | 50.0% / 1.48 | 50.0% / 1.34 | 84.7% / 1.30 |
| `sample1_sum_loop.s` | 11 | 90.9% / 1.11 | 90.9% / 1.11 | 90.9% / 1.11 | 90.9% / 1.11 | 90.9% / 1.49 | 9.1% / 1.45 | 90.9% / 1.11 |
| `t1_counted_loop.s` | 10 | 10.0% / 1.59 | 90.0% / 1.16 | 80.0% / 1.22 | 80.0% / 1.22 | 10.0% / 1.59 | 90.0% / 1.16 | 20.0% / 1.54 |
| `t2_nested_loops.s` | 16 | 31.2% / 1.50 | 68.8% / 1.27 | 37.5% / 1.46 | 56.2% / 1.35 | 31.2% / 1.50 | 68.8% / 1.27 | 43.8% / 1.42 |
| `t3_alternating.s` | 16 | 31.2% / 1.52 | 68.8% / 1.28 | 37.5% / 1.48 | 37.5% / 1.48 | 31.2% / 1.68 | 68.8% / 1.28 | 43.8% / 1.44 |
| `t4_calls.s` | 20 | 90.0% / 1.27 | 90.0% / 1.27 | 85.0% / 1.28 | 90.0% / 1.27 | 90.0% / 1.57 | 10.0% / 1.42 | 90.0% / 1.27 |

What it shows:

* **On lab sheet 4's four programs `btfn` is the best**: one comparison, no
  table, no training. The dynamic predictors pay a warm-up miss per branch,
  and these programs are too short to earn it back.
* **Alternating branches defeat 1-bit and 2-bit predictors.**
  `correlated.s` tests `i & 1` every iteration: T, N, T, N. A 1-bit
  predictor is wrong every time; a 2-bit counter that starts at 1 oscillates
  between 1 and 2 and is also always wrong. gshare sees the history and gets
  90%. (`t3_alternating.s` is too short for gshare to learn.)
* **Loops favour anything that predicts "taken"** for backward branches
  (`static-t`, `btfn`, `2bit`). 1-bit pays twice per loop run, which hurts in
  `nested_loops.s` and `t2_nested_loops.s`, where the inner loops run only
  3-5 times.
* **gshare needs history to warm up.** On short programs (`early_exit.s`,
  `gcd.s`, the sorts) its counters are spread over many history values and
  it does worse than a plain 2-bit counter. On long ones with patterns
  (`correlated.s`, `nested_loops.s`, `fibonacci.s`) it wins clearly. With
  only 64 entries, 6 bits of history is all it gets.
* **Accuracy matters less than it looks for CPI** when branches are rare or
  other stalls dominate: with `--latency hp`, `gcd.s` is mostly `remu`, a
  25-cycle divide, and its CPI only moves between 2.33 and 2.85 across
  the predictors.
* **A BTB matters as much as the direction.** `static-nt` and `not-taken`
  guess the same direction, but on `sample1_sum_loop.s` CPI is 1.49 against
  1.11: without a BTB every `j loop` costs 2 cycles.
* `2bit` is the textbook baseline: close to the best on loops, and never far
  behind on anything.

The course's sample tests run the same four predictors
(`tests/reference/lab4_branch/`), and every figure in the reference
implementation's goldens comes out exactly here: `b2_adversarial.s` with
`2bit` is 4985 cycles, 4185 forwards, 121 mispredicts (66.8%). Lab sheet
4's own figures all match too, except the `forwards = 12` it shows for
`t1_counted_loop.s` (23 here); since every `forwards` in the goldens
matches, the goldens decide.

## Why `jalr` always mispredicts here

A `jalr` target comes from a register that is read in ID and possibly
forwarded in EX, so IF cannot know it. It is predicted as pc + 4, which is
never right for `ret`. In `fibonacci.s` with the default `2bit` all 2150
`ret`s redirect (`jalr = 2150`, `redirects = 3224` = 1074 mispredicts +
2150) while the 2150 `call`s (`jal`, target known at fetch) cost nothing.
With `static-nt` the `call`s redirect too. In lab sheet 4's `t4_calls.s`
the 18 returns cost 36 cycles whichever predictor runs, which is why all
four score about the same there. Real processors keep a return address
stack for this; see the changes below.

## Demo

```bash
./rvsim tests/t1_counted_loop.s --batch --predictor not-taken | grep -E '^status|^mispred'  # 59 cycles, 9
./rvsim tests/t1_counted_loop.s --batch --predictor btfn | grep -E '^status|^mispred'       # 43 cycles, 1
./rvsim tests/t1_counted_loop.s --batch --trace | grep -E '^.cycle +[78]\]'  # a mispredict: 2 bubbles
./rvsim tests/t2_nested_loops.s --batch --predictor 1bit | grep -E '^status|^mispred'      # 76, 10
./rvsim tests/t2_nested_loops.s --batch --predictor 2bit | grep -E '^status|^mispred'      # 70, 7
./rvsim tests/t4_calls.s --batch | grep -E '^jal|^redirects'  # 33 jal free, 18 jalr cost 36 cycles
./rvsim tests/t4_calls.s --batch --predictor static-nt | grep status  # 344: every jal costs 2 too
./rvsim tests/programs/branches/correlated.s --batch --predictor gshare | grep accuracy  # 90.2%
./rvsim docs/examples/hazards.s --batch --diagram   # squashed rows after the loop branch
```

## Likely viva questions

* **What does a misprediction cost and why?** 2 cycles. The branch resolves
  in EX; by then IF and ID hold two instructions from the wrong path, which
  are squashed, and IF starts again at the right address in the next cycle.
  (Lab sheets 2 and 3 redirect IF in the same cycle EX resolves, so only
  the ID instruction is lost: 1 cycle, `--pipeline`.)
* **What does `redirects` count?** Every time EX sends IF elsewhere:
  conditional-branch mispredicts plus every `jalr` (plus every `jal` with
  `static-nt`). cycles = retired + 4 + 2 x redirects + stalls.
* **Why is `jal` free but `jalr` not?** IF pre-decodes the word: a `jal`'s
  target is pc + immediate, right there in the bits. A `jalr`'s target is a
  register, which IF cannot read.
* **Why does `static-nt` lose on jumps too?** It stands for no prediction
  hardware: without a BTB, IF does not know a `jal`'s target and fetches
  pc + 4 like for anything else. On `t4_calls.s` that is 344 cycles against
  278 for `not-taken`, which guesses the same directions.
* **Why does `btfn` beat the dynamic predictors on the lab's programs?** It
  knows from the address arithmetic what they must learn: a backward
  branch is a loop. Each dynamic predictor spends a warm-up miss per branch.
* **Which branches alias, and why does it matter?** pc[7:2] indexes 64
  entries, so branches 256 bytes apart share one, with no tag: one loop's
  exit can make another mispredict. No lab program is long enough to show
  it.
* **Why does a 2-bit counter beat a 1-bit one on loops?** One unusual outcome
  (the loop exit) moves a 2-bit counter from 3 to 2, which still predicts
  taken, so the next loop run starts right. A 1-bit predictor flips at once
  and misses again.
* **What does gshare XOR, and why XOR?** The branch's pc bits and the global
  history register. XOR spreads (branch, history) pairs over the table with
  one cheap gate, so the same branch can have different counters on
  different paths.
* **Why is the history updated at resolve and not at fetch?** Simplicity: no
  repair is needed after a misprediction. The cost is that a few branches
  fetched in between see slightly old history. Because of that, the index
  is saved with the branch so the update trains the counter that was read.
* **Where is the branch target buffer?** There is none as a table: IF decodes
  the fetched word and computes pc + immediate. That is an ideal BTB: it
  always hits for branches and `jal`, and never for `jalr`. `static-nt`
  models having none.
* **Why can't `jalr` be predicted?** Its target is a register value, unknown
  until ID/EX. A return address stack or a BTB that remembers the last target
  would fix most cases.
* **Does the predictor change the program's results?** No. Only timing. A
  wrong guess is squashed before it writes anything. The tests run every
  program under all seven predictors and require identical final states.

## Likely code changes

| Change | Where |
|--------|-------|
| add a predictor (say, a tournament of 2bit and gshare) | a new `branch_predictor_tournament.c` with a constructor, a row in `predictors[]` in `branch_predictor.c`, the name in `BRANCH_PREDICTOR_NAMES`, the file in the Makefile |
| change the table size | `BP_INDEX_BITS` in `branch_predictor_interface.h` (also the gshare history length) |
| mispredict penalty of 1 (redirect IF in the same cycle) | `--mispredict-penalty 1`, or `cfg->late_redirect` in `pipeline_default_config()`; the code is in `stage_if()` |
| start 2-bit counters at weakly taken | the `= 1` initialisation in `bp_two_bit_create()` / `bp_gshare_create()` |
| predict `ret` with a return address stack | in `predict_next()`: push pc + 4 on `jal`/`jalr` with `rd = ra`, pop on `jalr x0, 0(ra)`; check it in `resolve_control()` as now |
| resolve branches in ID (1-cycle penalty) | call `resolve_control()` from `stage_id` after reading operands, and make the hazard check stall a branch whose operands are still being computed |
| default predictor or hazard unit | `cfg->predictor`, `cfg->hazard` in `pipeline_default_config()` (`pipeline/pipeline_state.c`); what `--lab N` changes is `apply_lab()` in `main.c` |
| report per-branch accuracy | count hits and misses per pc in `resolve_control()` and print them in `pipeline_print_details()` (with `--stats`; the graded block, `pipeline_format_stats()`, must stay the reference's) |
