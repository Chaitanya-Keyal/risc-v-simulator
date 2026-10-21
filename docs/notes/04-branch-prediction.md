# Branch prediction - guessing the next pc

## In short

A branch's outcome is known only in EX, after IF has already fetched the
next instruction. The pipeline does not wait: IF guesses, and if EX finds the
guess wrong, the younger instruction in ID is thrown away and IF fetches the
right one in that same cycle, costing 1 cycle (one flush), as in simulator
lab sheet 2. Six predictors implement the `BranchPredictor` interface: three
fixed rules (`static-nt`, `static-t`, `btfn`) and three that learn (`1bit`,
`2bit`, `gshare`). The default is `static-nt`, the lab sheet's pipeline with
no prediction hardware at all: IF always continues at pc + 4, so every taken
branch and every jump (`j`, `call`, `ret`) costs a flush. The other five
assume a branch target buffer: the target of a branch or `jal` is computed
from the instruction bits at fetch, so only the direction of conditional
branches is guessed and `jal` is free. `gshare` does best on branches whose
outcome depends on other branches or follows a pattern. `jalr` (including
`ret`) is always predicted to fall through, so every return costs a flush.

## When the pipeline predicts and when it learns

| Step | Where | What |
|------|-------|------|
| predict | `predict_next()` in `stage_if` | for a conditional branch, call `predictor->predict(pc, target)`; fetch the target if it says taken, else pc + 4. `jal` goes to its target, except with `static-nt` (`predictor->sequential`: no BTB), where it goes to pc + 4; `jalr` to pc + 4 |
| carry | `PipeSlot.predicted_next`, `PipeSlot.prediction` | the guess travels with the branch |
| resolve | `resolve_control()` in `stage_ex` | real next pc = target if taken, else pc + 4; compare with `predicted_next` |
| learn | same place | `predictor->update(pc, target, taken, prediction)` for every conditional branch that reaches EX |
| recover | `p->redirect` | ID squashes its instruction and IF fetches the right address in the same cycle |
| count | `count_commit()` in `stage_wb` | branches, jumps, mispredictions, flushes and squashes count when the branch commits, so nothing fetched after the exit `ecall` counts |

A branch that is itself squashed (fetched down a wrong path) never reaches
EX, so it never trains the predictor.

Taking targets from the instruction bits at fetch is what a branch target
buffer (BTB) does in hardware. Here it always "hits", so a correctly
predicted taken branch costs nothing, and only the direction matters.
`static-nt` has no BTB: it is what the lab sheet builds first, a pipeline
that simply fetches pc + 4 and lets EX correct it.

`squashed instructions` in the statistics counts the instructions thrown
away from ID: one per misprediction, so it equals `flushes`.

## The interface

`pipeline/branch_predictor_interface.h`:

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
    void* state; /* the predictor's tables */
};
```

`branch_predictor_create(name)` in `branch_predictor.c` maps a name to a
constructor. Each predictor lives in its own file and keeps its tables in
`state`. Tables have `BP_ENTRIES` = 1024 entries indexed by
`BP_INDEX(pc)` = pc bits [11:2] (bits 1:0 are always 0).

## The predictors

| Name | File | Rule | Learns |
|------|------|------|--------|
| `static-nt` | `branch_predictor_static.c` | never taken: the same as having no predictor | no |
| `static-t` | `branch_predictor_static.c` | always taken | no |
| `btfn` | `branch_predictor_static.c` | taken if the target is backwards (`target <= pc`): loops go back, ifs go forward | no |
| `1bit` | `branch_predictor_1bit.c` | repeat the branch's last outcome (one bit per entry, starts not taken) | yes |
| `2bit` | `branch_predictor_2bit.c` | 2-bit saturating counter per entry, taken if 2 or 3 (starts at 1) | yes |
| `gshare` | `branch_predictor_gshare.c` | 2-bit counters indexed by pc XOR the last 10 outcomes | yes |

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
first execution of a loop branch is also a miss.

### gshare

```c
index = (BP_INDEX(pc) ^ history) & (BP_ENTRIES - 1);   /* predict */
...
counter[prediction.meta] += taken ? 1 : -1 (saturating);   /* update */
history = ((history << 1) | taken) & (BP_ENTRIES - 1);
```

`history` holds the outcomes of the last 10 branches resolved, so one branch
uses a different counter depending on the path that led to it. That learns
patterns (T, N, T, N; every third time) and correlations (branch B repeats
what branch A just did) that a per-branch counter cannot. History is updated
at resolve, not at fetch, so `update()` must train the same counter that
`predict()` read; the index travels with the branch in `meta`.

## Measured

Accuracy (correct / conditional branches) and CPI, forwarding unit, default
latencies (`./rvsim prog --pipeline --hazard forwarding --bp NAME`):

| program | branches | static-nt | static-t | btfn | 1bit | 2bit | gshare |
|---|---|---|---|---|---|---|---|
| `correlated.s` | 1200 | 41.8% / 1.25 | 58.2% / 1.18 | 58.2% / 1.18 | 16.6% / 1.36 | 24.8% / 1.32 | 97.9% / 1.01 |
| `early_exit.s` | 60 | 50.0% / 2.83 | 50.0% / 2.81 | 81.7% / 2.73 | 70.0% / 2.76 | 73.3% / 2.75 | 50.0% / 2.81 |
| `nested_loops.s` | 360 | 37.8% / 1.12 | 62.2% / 1.07 | 62.2% / 1.07 | 24.7% / 1.15 | 61.4% / 1.08 | 89.2% / 1.02 |
| `patterns.s` | 500 | 28.6% / 1.24 | 71.4% / 1.09 | 48.2% / 1.16 | 43.2% / 1.17 | 60.4% / 1.12 | 86.8% / 1.04 |
| `bubble_sort.s` | 128 | 39.1% / 1.36 | 60.9% / 1.30 | 71.9% / 1.28 | 64.8% / 1.30 | 73.4% / 1.28 | 61.7% / 1.30 |
| `insertion_sort.s` | 57 | 64.9% / 1.34 | 35.1% / 1.35 | 84.2% / 1.26 | 70.2% / 1.28 | 80.7% / 1.26 | 61.4% / 1.30 |
| `binary_search.s` | 78 | 78.2% / 1.25 | 21.8% / 1.29 | 78.2% / 1.16 | 79.5% / 1.16 | 83.3% / 1.15 | 82.1% / 1.15 |
| `sieve.s` | 315 | 13.3% / 1.42 | 86.7% / 1.20 | 73.7% / 1.23 | 80.0% / 1.22 | 88.3% / 1.19 | 74.6% / 1.23 |
| `collatz.s` | 555 | 58.7% / 1.26 | 41.3% / 1.22 | 82.5% / 1.07 | 65.8% / 1.13 | 81.4% / 1.08 | 83.1% / 1.07 |
| `gcd.s` | 43 | 60.5% / 2.39 | 39.5% / 2.26 | 60.5% / 2.19 | 74.4% / 2.15 | 76.7% / 2.14 | 65.1% / 2.18 |
| `matmul_int.s` | 100 | 22.0% / 1.44 | 78.0% / 1.39 | 78.0% / 1.39 | 56.0% / 1.41 | 74.0% / 1.40 | 63.0% / 1.41 |
| `fibonacci.s` | 2150 | 50.0% / 1.29 | 50.0% / 1.23 | 50.0% / 1.23 | 61.8% / 1.22 | 50.0% / 1.23 | 90.8% / 1.20 |
| `sample1_sum_loop.s` | 11 | 90.9% / 1.28 | 9.1% / 1.26 | 90.9% / 1.09 | 90.9% / 1.09 | 90.9% / 1.09 | 90.9% / 1.09 |

What it shows:

* **Alternating branches defeat 1-bit and 2-bit predictors.**
  `correlated.s` tests `i & 1` every iteration: T, N, T, N. A 1-bit
  predictor is wrong every time; a 2-bit counter that starts at 1 oscillates
  between 1 and 2 and is also always wrong. gshare sees the history and gets
  97.9%.
* **Loops favour anything that predicts "taken"** for backward branches
  (`static-t`, `btfn`, `2bit`). 1-bit pays twice per loop run, which hurts in
  `nested_loops.s`, where the inner loops run only 3-5 times.
* **gshare needs history to warm up.** On short programs (`early_exit.s`,
  `gcd.s`, the sorts) its counters are spread over many history values and
  it does worse than a plain 2-bit counter. On long ones with patterns
  (`fibonacci.s`, `patterns.s`) it wins clearly.
* **Accuracy matters less than it looks for CPI** when branches are rare or
  other stalls dominate (`gcd.s` is mostly `remu`, a 25-cycle divide).
* **A BTB matters as much as the direction.** `static-nt` and `btfn` have
  the same accuracy on `sample1_sum_loop.s` (90.9%), but CPI 1.28 against
  1.09: without a BTB every `j loop` costs a flush.
* `2bit` is the textbook baseline: close to the best on loops, and never far
  behind on anything. `static-nt` is the default only because it is the lab
  sheet's pipeline.

## Why `jalr` always mispredicts here

A `jalr` target comes from a register that is read in ID and possibly
forwarded in EX, so IF cannot know it. It is predicted as pc + 4, which is
never right for `ret`. In `fibonacci.s` with `--bp 2bit` all 2150 `ret`s
mispredict (`jumps = 4300  mispredicted = 2150`) while the 2150 `call`s
(`jal`, target known at fetch) cost nothing. With `static-nt` the `call`s
mispredict too (`mispredicted = 4300`). Real processors keep a return address stack
for this; see the changes below.

## Demo

```bash
F="--pipeline --hazard forwarding"
./rvsim tests/sample1_sum_loop.s --pipeline | grep -E 'flushes|branches|jumps'   # lab sheet: 11 flushes
./rvsim tests/programs/branches/patterns.s $F --bp 2bit | tail -6
./rvsim tests/programs/branches/patterns.s $F --bp gshare | tail -6
./rvsim tests/programs/branches/nested_loops.s $F --bp 1bit | grep -E 'CPI|branches'
./rvsim tests/programs/branches/nested_loops.s $F --bp 2bit | grep -E 'CPI|branches'
./rvsim docs/examples/hazards.s $F --bp 2bit --diagram   # squashed rows after the loop branch
./rvsim tests/programs/calls/fibonacci.s $F --bp 2bit | grep jumps   # every ret mispredicts
```

## Likely viva questions

* **What does a misprediction cost and why?** 1 cycle. The branch resolves
  in EX; by then ID holds an instruction from the wrong path, which is
  squashed, and IF fetches from the right address in the same cycle. (The
  lab sheet counts it as one flush: sample1's 11 flushes are its ten `j
  loop` and the one taken `beq`.)
* **Why does `static-nt` lose on jumps too?** It stands for no prediction
  hardware: without a BTB, IF does not know a `jal`'s target and fetches
  pc + 4 like for anything else.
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
* **Does the predictor change the program's results?** No. Only timing. The
  tests run every program under all six predictors and require identical
  final states.

## Likely code changes

| Change | Where |
|--------|-------|
| add a predictor (say, a tournament of 2bit and gshare) | a new `branch_predictor_tournament.c` with a constructor, a row in `predictors[]` in `branch_predictor.c`, the name in `BRANCH_PREDICTOR_NAMES`, the file in the Makefile |
| change the table size | `BP_INDEX_BITS` in `branch_predictor_interface.h` (also the gshare history length) |
| start 2-bit counters at weakly taken | the `= 1` initialisation in `bp_two_bit_create()` / `bp_gshare_create()` |
| predict `ret` with a return address stack | in `predict_next()`: push pc + 4 on `jal`/`jalr` with `rd = ra`, pop on `jalr x0, 0(ra)`; check it in `resolve_control()` as now |
| resolve branches in ID (1-cycle penalty) | call `resolve_control()` from `stage_id` after reading operands, and make the hazard check stall a branch whose operands are still being computed |
| default predictor | `cfg->predictor` in `pipeline_default_config()` (`pipeline/pipeline_state.c`) |
| report per-branch accuracy | count hits and misses per pc in `resolve_control()` and print them in `pipeline_print_stats()` |
