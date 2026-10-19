#include "csr.h"

#include <string.h>

typedef struct {
    const char* name;
    uint32_t number;
} CsrName;

static const CsrName csr_names[] = {
    {"fflags", 0x001}, {"frm", 0x002},   {"fcsr", 0x003},
    {"cycle", 0xC00},  {"time", 0xC01},  {"instret", 0xC02},
    {"cycleh", 0xC80}, {"timeh", 0xC81}, {"instreth", 0xC82},
};

#define NUM_CSRS (sizeof(csr_names) / sizeof(csr_names[0]))

static const char* rm_names[8] = {"rne", "rtz", "rdn", "rup",
                                  "rmm", NULL,  NULL,  "dyn"};

int csr_from_name(const char* name) {
    for (unsigned i = 0; i < NUM_CSRS; i++) {
        if (strcmp(name, csr_names[i].name) == 0) {
            return (int)csr_names[i].number;
        }
    }
    return -1;
}

const char* csr_name(uint32_t csr) {
    for (unsigned i = 0; i < NUM_CSRS; i++) {
        if (csr_names[i].number == csr) return csr_names[i].name;
    }
    return NULL;
}

bool csr_read(const CPUState* cpu, uint32_t csr, uint32_t* value) {
    switch (csr) {
        case 0x001:
            *value = cpu->fcsr & FFLAGS_MASK;
            return true;
        case 0x002:
            *value = (cpu->fcsr >> FRM_SHIFT) & FRM_MASK;
            return true;
        case 0x003:
            *value = cpu->fcsr & 0xFF;
            return true;
        case 0xC00: /* cycle */
        case 0xC01: /* time */
            *value = (uint32_t)cpu->cycle_count;
            return true;
        case 0xC02:
            *value = (uint32_t)cpu->instret;
            return true;
        case 0xC80:
        case 0xC81:
            *value = (uint32_t)(cpu->cycle_count >> 32);
            return true;
        case 0xC82:
            *value = (uint32_t)(cpu->instret >> 32);
            return true;
        default:
            return false;
    }
}

bool csr_write(CPUState* cpu, uint32_t csr, uint32_t value) {
    switch (csr) {
        case 0x001:
            cpu->fcsr = (cpu->fcsr & ~FFLAGS_MASK) | (value & FFLAGS_MASK);
            return true;
        case 0x002:
            cpu->fcsr = (cpu->fcsr & ~(FRM_MASK << FRM_SHIFT)) |
                        ((value & FRM_MASK) << FRM_SHIFT);
            return true;
        case 0x003:
            cpu->fcsr = value & 0xFF;
            return true;
        default:
            return false; /* unknown, or a read-only counter */
    }
}

bool csr_is_fp(uint32_t csr) { return csr >= 0x001 && csr <= 0x003; }

int rounding_mode_from_name(const char* name) {
    for (int i = 0; i < 8; i++) {
        if (rm_names[i] && strcmp(name, rm_names[i]) == 0) return i;
    }
    return -1;
}

const char* rounding_mode_name(uint32_t rm) { return rm_names[rm & 0x7]; }
