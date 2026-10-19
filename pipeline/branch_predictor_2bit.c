#include <stdlib.h>

#include "branch_predictor_interface.h"

/*
 * 2-bit saturating counters, one per table entry (indexed by pc):
 *
 *   0 strongly not taken   1 weakly not taken   2 weakly taken   3 strongly
 *                                                                taken
 * Predict taken when the counter is 2 or 3. A taken branch counts up, a
 * not-taken one down, saturating at 0 and 3. It takes two wrong guesses in
 * a row to flip the prediction, so a loop branch mispredicts only once per
 * loop run (on the exit). Counters start at 1, weakly not taken.
 */

typedef struct {
    uint8_t counter[BP_ENTRIES];
} TwoBitState;

static BranchPrediction two_bit_predict(BranchPredictor* bp, uint32_t pc,
                                        uint32_t target) {
    (void)target;
    TwoBitState* s = bp->state;
    return (BranchPrediction){s->counter[BP_INDEX(pc)] >= 2, 0};
}

static void two_bit_update(BranchPredictor* bp, uint32_t pc, uint32_t target,
                           bool taken, BranchPrediction prediction) {
    (void)target, (void)prediction;
    TwoBitState* s = bp->state;
    uint8_t* c = &s->counter[BP_INDEX(pc)];
    if (taken && *c < 3) (*c)++;
    if (!taken && *c > 0) (*c)--;
}

static void two_bit_destroy(BranchPredictor* bp) {
    free(bp->state);
    free(bp);
}

BranchPredictor* bp_two_bit_create(void) {
    BranchPredictor* bp = calloc(1, sizeof(*bp));
    TwoBitState* s = calloc(1, sizeof(*s));
    if (!bp || !s) {
        free(bp);
        free(s);
        return NULL;
    }
    for (unsigned i = 0; i < BP_ENTRIES; i++) s->counter[i] = 1;
    bp->name = "2bit";
    bp->predict = two_bit_predict;
    bp->update = two_bit_update;
    bp->destroy = two_bit_destroy;
    bp->state = s;
    return bp;
}
