#include <string.h>

#include "branch_predictor_interface.h"

typedef struct {
    const char* name;
    BranchPredictor* (*create)(void);
} PredictorEntry;

static const PredictorEntry predictors[] = {
    /* lab sheet 4's four */
    {"not-taken", bp_not_taken_create},
    {"btfn", bp_btfn_create},
    {"1bit", bp_one_bit_create},
    {"2bit", bp_two_bit_create},
    /* the pipeline of lab sheets 2 and 3, and two more for comparison */
    {"static-nt", bp_static_not_taken_create},
    {"static-t", bp_static_taken_create},
    {"gshare", bp_gshare_create},
};

static const PredictorEntry* find(const char* name) {
    for (size_t i = 0; i < sizeof(predictors) / sizeof(predictors[0]); i++) {
        if (strcmp(name, predictors[i].name) == 0) return &predictors[i];
    }
    return NULL;
}

BranchPredictor* branch_predictor_create(const char* name) {
    const PredictorEntry* e = find(name);
    return e ? e->create() : NULL;
}

bool branch_predictor_exists(const char* name) { return find(name) != NULL; }
