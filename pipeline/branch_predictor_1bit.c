#include <stdlib.h>

#include "branch_predictor_interface.h"

/*
 * 1-bit predictor: a table of BP_ENTRIES bits indexed by the branch's pc.
 * Each bit remembers the last outcome of the branches that map to it and
 * predicts the same again. A loop branch therefore mispredicts twice per
 * loop run: on the exit, and on the first iteration of the next run.
 */

typedef struct {
    uint8_t last_taken[BP_ENTRIES];
} OneBitState;

static BranchPrediction one_bit_predict(BranchPredictor* bp, uint32_t pc,
                                        uint32_t target) {
    (void)target;
    OneBitState* s = bp->state;
    return (BranchPrediction){s->last_taken[BP_INDEX(pc)] != 0, 0};
}

static void one_bit_update(BranchPredictor* bp, uint32_t pc, uint32_t target,
                           bool taken, BranchPrediction prediction) {
    (void)target, (void)prediction;
    OneBitState* s = bp->state;
    s->last_taken[BP_INDEX(pc)] = taken;
}

static void one_bit_destroy(BranchPredictor* bp) {
    free(bp->state);
    free(bp);
}

BranchPredictor* bp_one_bit_create(void) {
    BranchPredictor* bp = calloc(1, sizeof(*bp));
    OneBitState* s = calloc(1, sizeof(*s)); /* all "not taken" */
    if (!bp || !s) {
        free(bp);
        free(s);
        return NULL;
    }
    bp->name = "1bit";
    bp->predict = one_bit_predict;
    bp->update = one_bit_update;
    bp->destroy = one_bit_destroy;
    bp->state = s;
    return bp;
}
