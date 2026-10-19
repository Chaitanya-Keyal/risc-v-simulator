#include <string.h>

#include "branch_predictor_interface.h"

static const struct {
    const char* name;
    BranchPredictor* (*create)(void);
} predictors[] = {
    {"static-nt", bp_static_not_taken_create},
    {"static-t", bp_static_taken_create},
    {"btfn", bp_btfn_create},
    {"1bit", bp_one_bit_create},
    {"2bit", bp_two_bit_create},
    {"gshare", bp_gshare_create},
};

BranchPredictor* branch_predictor_create(const char* name) {
    for (size_t i = 0; i < sizeof(predictors) / sizeof(predictors[0]); i++) {
        if (strcmp(name, predictors[i].name) == 0) {
            return predictors[i].create();
        }
    }
    return NULL;
}
