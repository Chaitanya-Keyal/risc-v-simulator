#ifndef BRANCH_PREDICTOR_INTERFACE_H
#define BRANCH_PREDICTOR_INTERFACE_H

/*
 * The BranchPredictor contract: a struct of function pointers, so the
 * pipeline can use any predictor without knowing which one it is (the same
 * plug-in idea as the ISA registry).
 *
 * The IF stage calls predict() for every conditional branch it fetches. The
 * branch's target is computed from the instruction bits right there (the
 * pipeline pre-decodes fetched words, which plays the role of a branch
 * target buffer that always hits), so a predictor only decides the
 * direction, and a jal is redirected in IF for free. A `sequential`
 * predictor (static-nt) stands for no prediction hardware at all: no target
 * is computed at fetch, so jal too is fixed in EX, as in the pipeline of lab
 * sheets 2 and 3. not-taken (lab sheet 4) guesses the same direction but
 * keeps the free jal. When the branch resolves in EX, the
 * pipeline calls update() with the real outcome and the BranchPrediction that
 * predict() returned, so a predictor can stash private state in `meta` (gshare
 * stores the table index it used). Branches squashed before EX are never
 * updated.
 */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool taken;
    uint32_t meta; /* predictor-private, handed back to update() */
} BranchPrediction;

typedef struct BranchPredictor BranchPredictor;

struct BranchPredictor {
    const char* name;
    BranchPrediction (*predict)(BranchPredictor* bp, uint32_t pc,
                                uint32_t target);
    void (*update)(BranchPredictor* bp, uint32_t pc, uint32_t target,
                   bool taken, BranchPrediction prediction);
    void (*destroy)(BranchPredictor* bp);
    void* state;     /* the predictor's tables */
    bool sequential; /* no BTB: fetch always continues at pc + 4 */
};

/* Creates a predictor by name (see BRANCH_PREDICTOR_NAMES); NULL if the name
 * is unknown. */
BranchPredictor* branch_predictor_create(const char* name);

/* True if `name` is one of BRANCH_PREDICTOR_NAMES. */
bool branch_predictor_exists(const char* name);

#define BRANCH_PREDICTOR_NAMES \
    "not-taken, btfn, 1bit, 2bit, static-nt, static-t, gshare"

/* Pattern-history tables have 2^6 = 64 entries, indexed by pc bits [7:2]
 * (lab sheet 4): branches 256 bytes apart share an entry, with no tag. */
#define BP_INDEX_BITS 6
#define BP_ENTRIES (1u << BP_INDEX_BITS)
#define BP_INDEX(pc) (((pc) >> 2) & (BP_ENTRIES - 1))

/* Constructors, one per branch_predictor_*.c file */
BranchPredictor* bp_not_taken_create(void);
BranchPredictor* bp_static_not_taken_create(void);
BranchPredictor* bp_static_taken_create(void);
BranchPredictor* bp_btfn_create(void);
BranchPredictor* bp_one_bit_create(void);
BranchPredictor* bp_two_bit_create(void);
BranchPredictor* bp_gshare_create(void);

#endif /* BRANCH_PREDICTOR_INTERFACE_H */
