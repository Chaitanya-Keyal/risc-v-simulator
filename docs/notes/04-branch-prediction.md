# 04. Control hazards and branch prediction

Where the next instruction is becomes certain only in EX, when a branch
has compared its registers or a `jalr` has added its base register. By
then IF has already fetched two more instructions. The pipeline does not
wait: IF pre-decodes every word it fetches and guesses the next address
(a conditional branch asks the selected predictor, a `jal` goes straight
to its target, everything else to pc + 4). The guess travels with the
instruction, and EX compares it with the real next address: if they
differ, the two younger instructions in ID and IF are squashed and IF
fetches the right one in the next cycle, a 2-cycle penalty. So `jal`
costs nothing, a correctly predicted branch costs nothing, and `jalr`
always costs 2 cycles unless its target happens to be pc + 4. Four
predictors plug into one interface: `not-taken`, `btfn`, `1bit` and
`2bit` (the default), the last two with a 64-entry table indexed by
pc[7:2].

## Where the code is

| File | What | Written by |
|---|---|---|
| `pipeline/branch_predictor.h` | `BranchPredictor`, `BPState`, `bp_index()` | course |
| `pipeline/branch_predictor.c` | `bp_find()`: the table of predictors | course |
| `pipeline/bp_static.c` | `not-taken` (given) and `btfn` (`predict_btfn()`) | course / ours |
| `pipeline/bp_dynamic.c` | `1bit` and `2bit`: predict and update functions | ours |
| `pipeline/pipeline.c` | `predict_next()`, the branch part of `stage_ex()`, the redirect in `stage_id()`/`stage_if()` | ours (`imm_b()`, `imm_j()` given) |

## 1. Predicting in IF: `predict_next()`

```c
/* Where to fetch after the word `raw` at `pc`. */
static inline uint32_t predict_next(const PipelineState *p, uint32_t pc, uint32_t raw) {
    uint32_t opcode = raw & 0x7F;
    if (opcode == OPC_BRANCH) {
        uint32_t target = pc + (uint32_t)imm_b(raw);
        return p->cfg.predictor->predict(&p->bp, pc, target) ? target : pc + 4;
    }
    if (opcode == OPC_JAL) return pc + (uint32_t)imm_j(raw);
    return pc + 4;
}
```

`stage_if()` calls it on every word it fetches and makes the result both
the word's `pred_next` and the next `fetch_pc`. It needs only the opcode
and the immediate (`imm_b()`, `imm_j()`): a few gates in hardware,
standing in for a branch target buffer that always hits. So the target of
a branch or a `jal` is known in IF, and only the DIRECTION of a
conditional branch is ever guessed.

* **Conditional branch**: the predictor says taken or not.
* **`jal`**: always taken, and its target is in the instruction: fetch
  it next. No guess at all.
* **Anything else, `jalr` included**: pc + 4. A `jalr`'s target is a
  register plus an offset; the register's value exists only in EX.

`pred_next` travels with the instruction: IF/ID, then ID/EX (a stall
leaves IF/ID untouched, so it survives), and EX compares it with the
real next address.

## 2. Resolving in EX

The handler (through `run_handler()`, note 02) computes the real next
address, `next_pc`. Then:

```c
    if (c->is_branch) {
        p->stats.branches++;
        if (next_pc != d->pred_next) p->stats.branch_mispredicts++;
        p->cfg.predictor->update(&p->bp, d->pc, d->pc + (uint32_t)d->instr.imm,
                                 next_pc != d->pc + 4);
    } else if (c->is_jump) {
        if (d->instr.opcode == OPC_JAL) p->stats.jal++;
        else                            p->stats.jalr++;
    }

    /* IF guessed wrong (a mispredicted branch, or a jalr, which is never
     * predicted): the two instructions fetched after this one are on the
     * wrong path. */
    if (next_pc != d->pred_next) {
        o->redirect = 1;
        o->target = next_pc;
        p->stats.redirects++;
    }
```

* A branch is counted, and is a mispredict if `next_pc` differs from the
  guess. The predictor learns the outcome, `taken` meaning "did not
  continue at pc + 4".
* One comparison covers every case: a wrong branch guess and a `jalr`
  (guessed pc + 4) both show up as `next_pc != pred_next`. A `jal` never
  does, since IF already used its real target.

### The redirect: which two instructions, and why 2 cycles

In the cycle a branch is in EX, the instruction fetched right after it
is in ID and IF is fetching the one after that. On a redirect,
`pipeline_step()` passes `squash` to `stage_id()`, which turns ID/EX
into a bubble and counts the instruction in ID as squashed, and
`stage_if()` counts the instruction at `fetch_pc` as squashed too, fetches
nothing, and sets `fetch_pc` to the target. The right instruction is
fetched in the next cycle. `tests/programs/timing/branch_mispredict.s`:
a taken forward branch, which every predictor gets wrong (`btfn` says
forward = not taken, the 1-bit table starts at not taken, the 2-bit
counters at weakly not taken):

```
                                           1 1 1 1 1
cycle                    1 2 3 4 5 6 7 8 9 0 1 2 3 4
  000 addi t0, x0, 1     F D X M W
  004 nop                  F D X M W
  008 nop                    F D X M W
  00c bne t0, x0, target       F D X M W
x 010 addi t1, x0, 99            F D
x 014 addi t2, x0, 99              F
  018 addi a7, x0, 10                F D X M W
  01c nop                              F D X M W
  020 nop                                F D X M W
  024 ecall                                F D X M W
- 028 (past the code)                        F D
- 02c (past the code)                          F
```

The `bne` is fetched in cycle 4 and resolved in EX in cycle 6. The two
`addi t?, x0, 99` (cycles 5 and 6 in IF) are squashed, and the target is
fetched in cycle 7. Had IF guessed right, the target would have been
fetched in cycle 5: 2 cycles lost, which is the 2 in
`cycles = retired + 4 + stalls + 2 x redirects` (8 + 4 + 2 = 14):

```
$ ./rvsim tests/programs/timing/branch_mispredict.s --batch | grep -E '^(status|branches|mispredicts|redirects|squashed)'
status = ECALL_EXIT   cycles = 14
branches        = 1
mispredicts     = 1
redirects       = 1
squashed        = 2
```

The same with all four predictors. Why 2: the right next instruction
should be fetched in the cycle after the branch's IF, but it is known
only at the end of the branch's EX, two cycles later; the two words
fetched in between (while the branch was in ID and in EX) are the ones
thrown away. (A design that resolved branches in ID would lose 1 cycle,
at the price of a comparator, and forwarding into it, in ID; this
pipeline resolves everything in EX.)

## 3. `jal` is free, `jalr` costs 2 cycles

`tests/programs/timing/jal_jalr.s` is a call and a return:

```asm
main:
    jal  ra, func
    addi a7, x0, 10
    nop
    nop
    ecall
func:
    addi t0, x0, 7
    nop
    nop
    jalr x0, 0(ra)
```

```
                                        1 1 1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5
  000 jal ra, func    F D X M W
  014 addi t0, x0, 7    F D X M W
  018 nop                 F D X M W
  01c nop                   F D X M W
  020 jalr x0, 0(ra)          F D X M W
x 024 (past the code)           F D
x 028 (past the code)             F
  004 addi a7, x0, 10               F D X M W
  008 nop                             F D X M W
  00c nop                               F D X M W
  010 ecall                               F D X M W
- 014 addi t0, x0, 7                        F D
- 018 nop                                     F
```

The `jal` is fetched in cycle 1 and `func` in cycle 2: no bubble. (Its
`rd`, `ra`, is still written the normal way, in WB, from the handler's
result.) The `jalr` predicts pc + 4 (0x24, past the end), finds its real
target 0x4 in EX in cycle 7, and the two words behind it are squashed:
9 retired + 4 + 2 = 15 cycles, under every predictor:

```
$ ./rvsim tests/programs/timing/jal_jalr.s --batch | grep -E '^(status|jal|jalr|redirects|squashed)'
status = ECALL_EXIT   cycles = 15
jal             = 1
jalr            = 1
redirects       = 1
squashed        = 2
```

(The two `-` rows at the end are `func`'s first words, fetched after the
final `ecall` and dropped when it reached EX.) `ret` is `jalr x0, 0(ra)`,
so every return costs 2 cycles.

A `jalr` whose target IS pc + 4 costs nothing, because the guess was
right by accident: `tests/programs/timing/jalr_to_next.s` jumps through
`t0` to the next instruction.

```
                                        1 1 1 1
cycle                 1 2 3 4 5 6 7 8 9 0 1 2 3
  000 la t0 (lui)     F D X M W
  004 la t0 (addi)      F D X M W
  008 nop                 F D X M W
  00c nop                   F D X M W
  010 jalr x0, 0(t0)          F D X M W
  014 addi a7, x0, 10           F D X M W
  018 nop                         F D X M W
  01c nop                           F D X M W
  020 ecall                           F D X M W
- 024 (past the code)                   F D
- 028 (past the code)                     F
```

```
$ ./rvsim tests/programs/timing/jalr_to_next.s --batch | grep -E '^(status|jalr|redirects|squashed)'
status = ECALL_EXIT   cycles = 13
jalr            = 1
redirects       = 0
squashed        = 0
```

It is counted as a `jalr`, but it is not a redirect: 9 + 4 = 13 cycles.
This is why `redirects` can be smaller than `mispredicts + jalr`.

## 4. The predictor plug-in interface

```c
#define BP_TABLE_BITS 6
#define BP_TABLE_SIZE (1 << BP_TABLE_BITS)   /* 64 entries */

typedef struct {
    uint8_t table[BP_TABLE_SIZE];
} BPState;

/* Branch PCs are word-aligned, so the low 2 bits carry no information:
 * entry = pc[7:2]. Branches whose PCs differ by a multiple of 256 bytes
 * share (alias to) the same entry. */
static inline int bp_index(uint32_t pc) {
    return (int)((pc >> 2) & (BP_TABLE_SIZE - 1));
}

typedef struct {
    const char *name;
    const char *description;
    void (*reset)(BPState *s);
    /* 1 = predict taken. `target` is the branch's taken address. */
    int  (*predict)(const BPState *s, uint32_t pc, uint32_t target);
    /* Called in EX once the real outcome is known. */
    void (*update)(BPState *s, uint32_t pc, uint32_t target, int taken);
} BranchPredictor;
```

* A predictor only answers "taken or not" for a conditional branch;
  where the branch goes is the pre-decoder's job.
* The pipeline owns the state (`p->bp`), resets it through `reset()` in
  `pipeline_reset()`, asks `predict()` in IF and calls `update()` in EX.
  Each predictor decides what an entry means.
* `bp_find()` picks a predictor by the name given to `--predictor`.

**The table**: 64 one-byte entries, entry = bits 7:2 of the branch's
pc. The two low bits are always 0 for a word-aligned branch, so they are
skipped. Two branches whose addresses differ by a multiple of 256 bytes
(64 words) share an entry: they ALIAS, and each one's outcomes disturb
the other's predictions. There are no tags to tell them apart.

## 5. The four predictors

### `not-taken`

`predict_not_taken()` returns 0: always fall through. No state. Every
taken branch costs 2 cycles, so every loop back-edge costs 2 cycles per
iteration.

### `btfn`: backward taken, forward not taken

```c
static int predict_btfn(const BPState *s, uint32_t pc, uint32_t target) {
    (void)s;
    return target < pc;
}
```

Loops close with a backward branch, taken on every iteration but the
last; forward branches usually skip code that is rarely needed. The
target is known in IF, so the rule costs no state. A loop costs one
mispredict per execution (its exit); a forward branch is wrong every
time it is taken.

### `1bit`: the last outcome

```c
static int predict_1bit(const BPState *s, uint32_t pc, uint32_t target) {
    (void)target;
    return s->table[bp_index(pc)];
}

static void update_1bit(BPState *s, uint32_t pc, uint32_t target, int taken) {
    (void)target;
    s->table[bp_index(pc)] = taken ? 1 : 0;
}
```

Each entry remembers the last outcome of the branch that used it,
starting at 0 (not taken, `reset_1bit()`). A loop branch is wrong twice
per execution of the loop: on its exit (it remembers "taken"), and on
the first iteration of the next execution (it now remembers "not
taken").

### `2bit`: a saturating counter

```c
/* One step towards the outcome, stopping at the ends (0 and CTR_MAX). */
static void update_2bit(BPState *s, uint32_t pc, uint32_t target, int taken) {
    (void)target;
    uint8_t *ctr = &s->table[bp_index(pc)];
    if (taken) {
        if (*ctr < CTR_MAX) (*ctr)++;
    } else {
        if (*ctr > 0) (*ctr)--;
    }
}
```

`predict_2bit()` returns `table[i] >= CTR_WEAK_TAKEN` (2), and
`reset_2bit()` fills the table with `CTR_WEAK_NOT_TAKEN` (1).

| Counter | Meaning | Predicts | After taken | After not taken |
|---|---|---|---|---|
| 0 | strongly not taken | not taken | 1 | 0 |
| 1 (start) | weakly not taken | not taken | 2 | 0 |
| 2 | weakly taken | taken | 3 | 1 |
| 3 | strongly taken | taken | 3 | 2 |

It takes two wrong outcomes in a row to change the prediction from a
"strong" state. A loop's exit moves a counter from 3 to 2, which still
predicts taken, so the next execution of the loop starts right: one
mispredict per execution instead of two, once warmed up. The price: a
fresh entry starts at 1, so a branch that is always taken is still
mispredicted once (1 becomes 2) before the counter predicts taken.

## 6. Update in EX, prediction in IF, in the same cycle

`pipeline_step()` runs EX before IF, so when a branch is resolved in EX
in some cycle, a branch fetched by IF in that same cycle is predicted
from the table AFTER the update. In hardware terms the table is written
in the first half of the cycle and read in the second, like the register
file.

For these four predictors the order can change a count only in a
contrived case. A correctly predicted branch never moves its entry across
the taken/not-taken line: a 1-bit entry already holds that outcome, and a
2-bit counter only moves away from the line (2 to 3, or 1 to 0). A
wrongly predicted branch redirects, and the redirect discards whatever IF
fetches in that cycle, prediction and all. The order would matter for a
predictor whose answer can change after a correct prediction, for example
one that keeps a history of recent outcomes.

The contrived case: the `taken` passed to `update()` is
`next_pc != pc + 4`. For a branch whose target is pc + 4 itself, taken
and not taken lead to the same place, so the pipeline never redirects for
it, and the predictor is told "not taken" whatever the condition was. If
its entry said "taken", that update crosses the line without a redirect,
which can affect another branch sharing the entry (and, in the same
cycle, one fetched right then). No test program has such a branch.

## 7. The counters

| Counter | Counted | Notes |
|---|---|---|
| `branches` | in EX, every conditional branch | wrong-path branches never reach EX and are not counted |
| `mispredicts` | in EX, a branch with `next_pc != pred_next` | |
| `accuracy` | `100 x (branches - mispredicts) / branches` | 100.0% if there are no branches; not graded |
| `jal` | in EX, every `jal` | never a redirect |
| `jalr` | in EX, every `jalr` | a redirect unless its target is pc + 4 |
| `redirects` | in EX, every `next_pc != pred_next` | `mispredicts + (jalr with target != pc + 4)` |
| `squashed` | `stage_id()` and `stage_if()`, on a redirect | always `2 x redirects` (note 02) |

So `mispredicts <= redirects <= mispredicts + jalr`. On the evaluator's
sample (`tests/evaluator/sample.s`): 5 branches, 2 mispredicts, 1 `jal`,
1 `jalr` (the return from `square`), 3 redirects = 2 + 1, squashed 6.

## 8. Worked examples

With the default `forward` unit none of these programs stalls (`stalls`
is 0 in every run below), so `cycles = retired + 4 + 2 x redirects`,
and every redirect is a mispredicted branch or a `jalr`.
`python3 tests/run_tests.py tests/programs/timing/` checks every counter
against the values derived by hand in the programs' comments.

### 8.1 `loop_predictors.s`: one loop, four predictors

```asm
main:
    addi t0, x0, 3
    nop
    nop
loop:
    addi t0, t0, -1
    nop
    nop
    bne  t0, x0, loop
    addi a7, x0, 10
    nop
    nop
    ecall
```

The `bne` runs three times: taken, taken, not taken.

```
$ for p in not-taken btfn 1bit 2bit; do echo "== $p"; ./rvsim tests/programs/timing/loop_predictors.s --batch --predictor $p | grep -E '^(status|mispredicts|redirects)'; done
== not-taken
status = ECALL_EXIT   cycles = 27
mispredicts     = 2
redirects       = 2
== btfn
status = ECALL_EXIT   cycles = 25
mispredicts     = 1
redirects       = 1
== 1bit
status = ECALL_EXIT   cycles = 27
mispredicts     = 2
redirects       = 2
== 2bit
status = ECALL_EXIT   cycles = 27
mispredicts     = 2
redirects       = 2
```

| Predictor | 1st (T) | 2nd (T) | 3rd (N) | Mispredicts | Cycles |
|---|---|---|---|---|---|
| `not-taken` | N wrong | N wrong | N right | 2 | 19 + 4 + 4 = 27 |
| `btfn` (backward) | T right | T right | T wrong | 1 | 19 + 4 + 2 = 25 |
| `1bit` (entry 0, 1, 1) | N wrong | T right | T wrong | 2 | 27 |
| `2bit` (counter 1, 2, 3) | N wrong | T right | T wrong | 2 | 27 |

With `2bit`: the counter starts at 1 (predict not taken: wrong, becomes
2), then 2 (taken: right, becomes 3), then 3 (taken: wrong on the exit,
becomes 2). A loop of three iterations is too short for the counter to
pay off. The diagram (the same for `1bit`):

```
                                         1 1 1 1 1 1 1 1 1 1 2 2 2 2 2 2 2 2
cycle                  1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7
  000 addi t0, x0, 3   F D X M W
  004 nop                F D X M W
  008 nop                  F D X M W
  00c addi t0, t0, -1        F D X M W
  010 nop                      F D X M W
  014 nop                        F D X M W
  018 bne t0, x0, loop             F D X M W
x 01c addi a7, x0, 10                F D
x 020 nop                              F
  00c addi t0, t0, -1                    F D X M W
  010 nop                                  F D X M W
  014 nop                                    F D X M W
  018 bne t0, x0, loop                         F D X M W
  00c addi t0, t0, -1                            F D X M W
  010 nop                                          F D X M W
  014 nop                                            F D X M W
  018 bne t0, x0, loop                                 F D X M W
x 00c addi t0, t0, -1                                    F D
x 010 nop                                                  F
  01c addi a7, x0, 10                                        F D X M W
  020 nop                                                      F D X M W
  024 nop                                                        F D X M W
  028 ecall                                                        F D X M W
- 02c (past the code)                                                F D
- 030 (past the code)                                                  F
```

The first `bne` falls through wrongly (the exit code at 0x1c is
squashed); the second is predicted taken, so IF fetches 0xc right behind
it with no bubble (a correctly predicted taken branch is free); the
third is predicted taken but falls through, and the loop body fetched
behind it is squashed. With `btfn` only that last one happens.

### 8.2 `predictor_aliasing.s`: two branches, one entry

Branch A, `bne t0, x0, far` at 0x00c, is taken (t0 = 1); branch B,
`beq t0, x0, skip` at 0x10c, is not taken. They are 256 bytes apart (60
`nop` words are planted between them with `.word`), so both use entry
(0x00c >> 2) & 63 = (0x10c >> 2) & 63 = 3.

| Predictor | A (taken) | B (not taken) | Mispredicts | Cycles |
|---|---|---|---|---|
| `not-taken` | wrong | right | 1 | 13 + 4 + 2 = 19 |
| `btfn` (both forward) | wrong | right | 1 | 19 |
| `1bit` | wrong (0), entry becomes 1 | wrong (1 says taken) | 2 | 21 |
| `2bit` | wrong (1), counter becomes 2 | wrong (2 says taken) | 2 | 21 |

```
$ for p in not-taken btfn 1bit 2bit; do echo "== $p"; ./rvsim tests/programs/timing/predictor_aliasing.s --batch --predictor $p | grep -E '^(status|mispredicts)'; done
== not-taken
status = ECALL_EXIT   cycles = 19
mispredicts     = 1
== btfn
status = ECALL_EXIT   cycles = 19
mispredicts     = 1
== 1bit
status = ECALL_EXIT   cycles = 21
mispredicts     = 2
== 2bit
status = ECALL_EXIT   cycles = 21
mispredicts     = 2
```

With its own entry, B would start at "not taken" in both dynamic
predictors and be predicted right; A's outcome, left in the shared
entry, makes it wrong. With `2bit`:

```
                                         1 1 1 1 1 1 1 1 1 1 2 2
cycle                  1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
  000 addi t0, x0, 1   F D X M W
  004 nop                F D X M W
  008 nop                  F D X M W
  00c bne t0, x0, far        F D X M W
x 010 nop (.word)              F D
x 014 nop (.word)                F
  100 nop                          F D X M W
  104 nop                            F D X M W
  108 nop                              F D X M W
  10c beq t0, x0, skip                   F D X M W
x 114 addi a7, x0, 10                      F D
x 118 nop                                    F
  110 addi t1, x0, 7                           F D X M W
  114 addi a7, x0, 10                            F D X M W
  118 nop                                          F D X M W
  11c nop                                            F D X M W
  120 ecall                                            F D X M W
- 124 (past the code)                                    F D
- 128 (past the code)                                      F
```

B is fetched in cycle 10 and predicted from entry 3, which A updated in
EX in cycle 6: taken, so IF jumps to `skip` (0x114) and the `addi t1` at
0x110 is skipped until B, in EX in cycle 12, redirects back to it.

### 8.3 The course's `b1_patterns.s` under the four predictors

`tests/reference/lab4_branch/b1_patterns.s` is a catalogue of branch
patterns: twelve counted loops of 2 to 24 iterations, always-taken,
never-taken, alternating and period-4 forward branches, a 30-iteration
loop, two nested loops, eight forward branches executed once each and
eight more short loops. It prints `703233` under every predictor and
the final registers are the same; only the timing changes.

```
$ for p in not-taken btfn 1bit 2bit; do echo "== $p"; ./rvsim tests/reference/lab4_branch/b1_patterns.s --batch --predictor $p | grep -E '^(status|CPI|forwards|mispredicts|accuracy)'; done
== not-taken
status = ECALL_EXIT   cycles = 1856
CPI             = 1.395
forwards        = 375
mispredicts     = 261
accuracy        = 20.4%
== btfn
status = ECALL_EXIT   cycles = 1432
CPI             = 1.077
forwards        = 401
mispredicts     = 49
accuracy        = 85.1%
== 1bit
status = ECALL_EXIT   cycles = 1506
CPI             = 1.132
forwards        = 399
mispredicts     = 86
accuracy        = 73.8%
== 2bit
status = ECALL_EXIT   cycles = 1476
CPI             = 1.110
forwards        = 400
mispredicts     = 71
accuracy        = 78.4%
```

| Predictor | Cycles | Mispredicts | Accuracy | CPI | Squashed |
|---|---|---|---|---|---|
| `not-taken` | 1856 | 261 | 20.4% | 1.395 | 522 |
| `btfn` | 1432 | 49 | 85.1% | 1.077 | 98 |
| `1bit` | 1506 | 86 | 73.8% | 1.132 | 172 |
| `2bit` | 1476 | 71 | 78.4% | 1.110 | 142 |

In every run: 1330 retired, 328 branches, 4 `jal`, 0 `jalr`, 0 stalls,
and redirects = mispredicts. So `cycles = 1330 + 4 + 2 x mispredicts`
(for `btfn`: 1334 + 98 = 1432), and `--single-cycle` takes 1330 cycles.
These figures are exactly the course's (the comment at the top of the
program, and its `expected/` outputs; `tests/check_reference.py` checks
them).

**Where the mispredicts come from.** Counted per branch from the
`--trace` output: a branch was mispredicted when, in the cycle after it
was in EX, both ID and EX are empty. For one branch, `alt`'s `beq` at
0x180:

```
$ for p in not-taken btfn 1bit 2bit; do echo "$p: $(./rvsim tests/reference/lab4_branch/b1_patterns.s --batch --trace --predictor $p | grep -A1 'EX 0x00000180' | grep -c 'ID ---------- | EX ----------')"; done
not-taken: 4
btfn: 4
1bit: 8
2bit: 4
```

Done for every branch and grouped:

| Branches | Executions | `not-taken` | `btfn` | `1bit` | `2bit` |
|---|---|---|---|---|---|
| 12 counted loops, 2 to 24 iterations (`lp0`-`lp11`) | 117 | 105 | 12 | 24 | 24 |
| the back-edges of the five single-loop blocks (`fwd_t`, `fwd_n`, `alt`, `per4`, `long_lp`) | 70 | 65 | 5 | 10 | 8 |
| forward, always taken (`fwd_t`'s `beq`) | 6 | 6 | 6 | 1 | 0 |
| forward, never taken (`fwd_n`'s `beq`) | 6 | 0 | 0 | 0 | 0 |
| forward, alternating T N T N (`alt`'s `beq`) | 8 | 4 | 4 | 8 | 4 |
| forward, period 4: N N N T (`per4`'s `beq`) | 20 | 5 | 5 | 9 | 5 |
| eight forward branches, never taken, once each (`cold0`-`cold7`) | 8 | 0 | 0 | 0 | 1 |
| two nested loops, inner and outer branches | 49 | 40 | 9 | 18 | 13 |
| eight short loops, 9 down to 2 iterations (`desc0`-`desc7`) | 44 | 36 | 8 | 16 | 16 |
| total | 328 | 261 | 49 | 86 | 71 |

What it shows:

* **`btfn` wins on this program** because most branches are loop
  back-edges of short loops. `btfn` predicts a back-edge right from its
  first execution and pays only the exit. The dynamic predictors start
  at "not taken", so a new loop usually costs them a warm-up mispredict
  as well as the exit: 2 per loop instead of 1 (24 for the 12 counted
  loops).
* **`2bit` beats `1bit`** where a pattern has isolated exceptions: the
  period-4 branch (5 against 9) and the nested loops (13 against 18),
  whose inner branch is re-entered after each exit. One odd outcome moves
  a 2-bit counter only one step.
* **Aliasing shows up in `2bit`**, in both directions. `fwd_t`'s `beq`
  at 0x138 shares entry 14 with `lp1`'s `blt` at 0x038, which leaves the
  counter at 2, so the always-taken `beq` is predicted taken from the
  start (0 mispredicts, where `1bit` has 1). Aliasing also explains the
  alternating branch (4 against 8). On an entry of its own, a 2-bit
  counter that starts at 1 swings 1-2-1-2 on T N T N and misses all 8
  outcomes, exactly as `1bit` does (a per-branch counter cannot represent
  an alternating pattern, as Lab Sheet 4 says). Here `alt`'s `beq` at
  0x180 shares entry 32 with `lp4`'s `blt` at 0x080, whose loop (taken 5
  times, then not) leaves the counter at 2, so it swings 2-3-2-3 and
  always predicts taken: right on the 4 taken outcomes, wrong on the 4
  others. The same entry then costs `cold3`'s `bne` at 0x280: `alt`
  leaves it at 2 (weakly taken), so this never-taken branch is
  mispredicted once.
* **`forwards` changes with the predictor** (375, 401, 399, 400) though
  the program is the same. In the `alt` and `per4` blocks, the `andi t4,
  t2, ...` at the top of the loop reads `t2`, which the `addi t2, t2, 1`
  two instructions earlier (before the back-edge `blt`) wrote. When the
  back-edge is predicted right, the `addi` is in WB when the `andi` is in
  EX: one forward from MEM/WB. When it is mispredicted, the redirect's
  two bubbles put the `addi` out of the pipeline and the `andi` reads the
  register file. From the trace: `btfn` predicts all 7 + 19 taken
  back-edges of those two loops right, `not-taken` none, and
  401 - 375 = 26 = 7 + 19.
