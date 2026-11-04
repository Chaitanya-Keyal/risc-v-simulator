#include <stdlib.h>

#include "branch_predictor_interface.h"

/*
 * Static predictors: a fixed rule, no tables, nothing learned.
 *   not-taken  always not taken (jal is still redirected in IF)
 *   static-nt  always not taken, and no branch target buffer either, so
 *              fetch just continues at pc + 4, jal included (lab sheets 2
 *              and 3)
 *   static-t   always taken
 *   btfn       backward taken, forward not taken: loops branch backwards
 *              and usually repeat, if-statements branch forwards. A branch
 *              to itself (target == pc) counts as forward, as in lab
 *              sheet 4.
 */

static BranchPrediction predict_not_taken(BranchPredictor* bp, uint32_t pc,
                                          uint32_t target) {
    (void)bp, (void)pc, (void)target;
    return (BranchPrediction){false, 0};
}

static BranchPrediction predict_taken(BranchPredictor* bp, uint32_t pc,
                                      uint32_t target) {
    (void)bp, (void)pc, (void)target;
    return (BranchPrediction){true, 0};
}

static BranchPrediction predict_btfn(BranchPredictor* bp, uint32_t pc,
                                     uint32_t target) {
    (void)bp;
    return (BranchPrediction){target < pc, 0};
}

static void update_nothing(BranchPredictor* bp, uint32_t pc, uint32_t target,
                           bool taken, BranchPrediction prediction) {
    (void)bp, (void)pc, (void)target, (void)taken, (void)prediction;
}

static void destroy_static(BranchPredictor* bp) { free(bp); }

static BranchPredictor* make_static(
    const char* name,
    BranchPrediction (*predict)(BranchPredictor*, uint32_t, uint32_t)) {
    BranchPredictor* bp = calloc(1, sizeof(*bp));
    if (!bp) return NULL;
    bp->name = name;
    bp->predict = predict;
    bp->update = update_nothing;
    bp->destroy = destroy_static;
    return bp;
}

BranchPredictor* bp_not_taken_create(void) {
    return make_static("not-taken", predict_not_taken);
}

BranchPredictor* bp_static_not_taken_create(void) {
    BranchPredictor* bp = make_static("static-nt", predict_not_taken);
    if (bp) bp->sequential = true;
    return bp;
}

BranchPredictor* bp_static_taken_create(void) {
    return make_static("static-t", predict_taken);
}

BranchPredictor* bp_btfn_create(void) {
    return make_static("btfn", predict_btfn);
}
