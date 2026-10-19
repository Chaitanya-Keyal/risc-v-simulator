#include <stdlib.h>

#include "branch_predictor_interface.h"

/*
 * gshare: 2-bit counters like branch_predictor_2bit.c, but indexed by
 * (pc bits XOR global history). The global history register holds the
 * outcomes of the last BP_INDEX_BITS branches (1 = taken), so the same
 * branch uses different counters depending on how execution got there.
 * That lets it learn patterns a per-branch counter cannot, such as a branch
 * that alternates or one that depends on an earlier branch.
 *
 * History is updated when a branch resolves (not speculatively at fetch),
 * so update() must train the counter predict() read -- the index travels
 * with the branch in BranchPrediction.meta.
 */

typedef struct {
    uint8_t counter[BP_ENTRIES];
    uint32_t history;
} GshareState;

static BranchPrediction gshare_predict(BranchPredictor* bp, uint32_t pc,
                                       uint32_t target) {
    (void)target;
    GshareState* s = bp->state;
    uint32_t index = (BP_INDEX(pc) ^ s->history) & (BP_ENTRIES - 1);
    return (BranchPrediction){s->counter[index] >= 2, index};
}

static void gshare_update(BranchPredictor* bp, uint32_t pc, uint32_t target,
                          bool taken, BranchPrediction prediction) {
    (void)pc, (void)target;
    GshareState* s = bp->state;
    uint8_t* c = &s->counter[prediction.meta];
    if (taken && *c < 3) (*c)++;
    if (!taken && *c > 0) (*c)--;
    s->history = ((s->history << 1) | (taken ? 1u : 0u)) & (BP_ENTRIES - 1);
}

static void gshare_destroy(BranchPredictor* bp) {
    free(bp->state);
    free(bp);
}

BranchPredictor* bp_gshare_create(void) {
    BranchPredictor* bp = calloc(1, sizeof(*bp));
    GshareState* s = calloc(1, sizeof(*s));
    if (!bp || !s) {
        free(bp);
        free(s);
        return NULL;
    }
    for (unsigned i = 0; i < BP_ENTRIES; i++) s->counter[i] = 1;
    bp->name = "gshare";
    bp->predict = gshare_predict;
    bp->update = gshare_update;
    bp->destroy = gshare_destroy;
    bp->state = s;
    return bp;
}
