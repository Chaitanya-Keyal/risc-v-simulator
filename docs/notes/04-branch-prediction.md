# Branch prediction - guessing the next pc

## In short

A branch's outcome is known only in EX, two stages after IF has to fetch the
next instruction. The pipeline does not wait: IF guesses, and if EX finds the
guess wrong, the two younger instructions (in IF and ID) are thrown away and
fetch restarts at the right address, costing 2 cycles. The target of a branch
or `jal` is computed from the instruction bits at fetch, so only the
direction of conditional branches is guessed. Six predictors implement the
`BranchPredictor` interface: three fixed rules (`static-nt`, `static-t`,
`btfn`) and three that learn (`1bit`, `2bit`, `gshare`). The default is
`2bit`; `gshare` does best on branches whose outcome depends on other
branches or follows a pattern. `jalr` (including `ret`) is always predicted to
fall through, so every return costs 2 cycles.

## When the pipeline predicts and when it learns

| Step | Where | What |
|------|-------|------|
| predict | `predict_next()` in `stage_if` | for a conditional branch, call `predictor->predict(pc, target)`; fetch the target if it says taken, else pc + 4. `jal` always goes to its target; `jalr` to pc + 4 |
| carry | `PipeSlot.predicted_next`, `PipeSlot.prediction` | the guess travels with the branch |
| resolve | `resolve_control()` in `stage_ex` | real next pc = target if taken, else pc + 4; compare with `predicted_next` |
| learn | same place | `predictor->update(pc, target, taken, prediction)` for every conditional branch that reaches EX |
| recover | `p->redirect` | ID squashes its instruction, IF fetches nothing this cycle, then fetches the right address |

A branch that is itself squashed (fetched down a wrong path) never reaches
EX, so it never trains the predictor.

Taking targets from the instruction bits at fetch is what a branch target
buffer (BTB) does in hardware. Here it always "hits", so a correctly
predicted taken branch costs nothing, and only the direction matters.

`squashed instructions` in the statistics counts the instruction thrown away
from ID: one per misprediction. The second lost cycle is the fetch slot of the
resolving cycle, which is never filled.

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
latencies (`./rvsim prog --batch --bp NAME`):

| program | branches | static-nt | static-t | btfn | 1bit | 2bit | gshare |
|---|---|---|---|---|---|---|---|
| `correlated.s` | 1200 | 41.8% / 1.50 | 58.2% / 1.36 | 58.2% / 1.36 | 16.6% / 1.71 | 24.8% / 1.64 | 97.9% / 1.02 |
| `early_exit.s` | 60 | 50.0% / 2.92 | 50.0% / 2.92 | 81.7% / 2.78 | 70.0% / 2.83 | 73.3% / 2.82 | 50.0% / 2.92 |
| `nested_loops.s` | 360 | 37.8% / 1.24 | 62.2% / 1.15 | 62.2% / 1.15 | 24.7% / 1.29 | 61.4% / 1.15 | 89.2% / 1.04 |
| `patterns.s` | 500 | 28.6% / 1.42 | 71.4% / 1.17 | 48.2% / 1.31 | 43.2% / 1.34 | 60.4% / 1.24 | 86.8% / 1.08 |
| `bubble_sort.s` | 128 | 39.1% / 1.50 | 60.9% / 1.40 | 71.9% / 1.34 | 64.8% / 1.38 | 73.4% / 1.34 | 61.7% / 1.39 |
| `insertion_sort.s` | 57 | 64.9% / 1.36 | 35.1% / 1.47 | 84.2% / 1.29 | 70.2% / 1.34 | 80.7% / 1.30 | 61.4% / 1.37 |
| `binary_search.s` | 78 | 78.2% / 1.23 | 21.8% / 1.49 | 78.2% / 1.23 | 79.5% / 1.22 | 83.3% / 1.21 | 82.1% / 1.21 |
| `sieve.s` | 315 | 13.3% / 1.67 | 86.7% / 1.24 | 73.7% / 1.31 | 80.0% / 1.27 | 88.3% / 1.23 | 74.6% / 1.31 |
| `collatz.s` | 555 | 58.7% / 1.32 | 41.3% / 1.44 | 82.5% / 1.14 | 65.8% / 1.27 | 81.4% / 1.15 | 83.1% / 1.14 |
| `gcd.s` | 43 | 60.5% / 2.34 | 39.5% / 2.47 | 60.5% / 2.34 | 74.4% / 2.26 | 76.7% / 2.24 | 65.1% / 2.31 |
| `matmul_int.s` | 100 | 22.0% / 1.50 | 78.0% / 1.41 | 78.0% / 1.41 | 56.0% / 1.45 | 74.0% / 1.42 | 63.0% / 1.44 |
| `fibonacci.s` | 2150 | 50.0% / 1.32 | 50.0% / 1.32 | 50.0% / 1.32 | 61.8% / 1.31 | 50.0% / 1.32 | 90.8% / 1.27 |
| `sample1_sum_loop.s` | 11 | 90.9% / 1.15 | 9.1% / 1.49 | 90.9% / 1.15 | 90.9% / 1.15 | 90.9% / 1.15 | 90.9% / 1.15 |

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
* `2bit` is the default: the textbook baseline, close to the best on loops,
  and never far behind on anything.

## Why `jalr` always mispredicts here

A `jalr` target comes from a register that is read in ID and possibly
forwarded in EX, so IF cannot know it. It is predicted as pc + 4, which is
never right for `ret`. In `fibonacci.s` all 2150 `ret`s mispredict
(`jumps = 4300  mispredicted = 2150`) while the 2150 `call`s (`jal`, target
known at fetch) cost nothing. Real processors keep a return address stack
for this; see the changes below.

## Demo

```bash
./rvsim tests/programs/branches/patterns.s --batch --bp 2bit | tail -6
./rvsim tests/programs/branches/patterns.s --batch --bp gshare | tail -6
./rvsim tests/programs/branches/nested_loops.s --batch --bp 1bit | grep -E 'CPI|branches'
./rvsim tests/programs/branches/nested_loops.s --batch --bp 2bit | grep -E 'CPI|branches'
./rvsim docs/examples/hazards.s --batch --diagram      # squashed rows after the loop branch
./rvsim tests/programs/calls/fibonacci.s --batch | grep jumps   # every ret mispredicts
```

## Likely viva questions

* **What does a misprediction cost and why?** 2 cycles. The branch resolves
  in EX; by then IF and ID hold instructions from the wrong path.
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
  always hits for branches and `jal`, and never for `jalr`.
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
