#include "cpu_state.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const char* abi_names[NUM_REGS] = {
    "zero", "ra", "sp", "gp", "tp",  "t0",  "t1", "t2", "s0", "s1", "a0",
    "a1",   "a2", "a3", "a4", "a5",  "a6",  "a7", "s2", "s3", "s4", "s5",
    "s6",   "s7", "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6"};

static const char* fp_abi_names[NUM_REGS] = {
    "ft0", "ft1", "ft2",  "ft3",  "ft4", "ft5", "ft6",  "ft7",
    "fs0", "fs1", "fa0",  "fa1",  "fa2", "fa3", "fa4",  "fa5",
    "fa6", "fa7", "fs2",  "fs3",  "fs4", "fs5", "fs6",  "fs7",
    "fs8", "fs9", "fs10", "fs11", "ft8", "ft9", "ft10", "ft11"};

void cpu_reset(CPUState* cpu, uint32_t start_pc) {
    memset(cpu, 0, sizeof(*cpu));
    cpu->pc = start_pc;
    cpu->next_pc = start_pc;
    cpu->status = CPU_RUNNING;
}

uint32_t cpu_read_reg(const CPUState* cpu, int idx) {
    if (idx == 0) return 0;
    return cpu->regs[idx & 0x1F];
}

void cpu_write_reg(CPUState* cpu, int idx, uint32_t value) {
    if (idx == 0) return; /* x0 hardwired to zero, writes silently discarded */
    cpu->regs[idx & 0x1F] = value;
    cpu->written |= 1u << (idx & 0x1F);
}

uint32_t cpu_read_freg(const CPUState* cpu, int idx) {
    return cpu->fregs[idx & 0x1F];
}

void cpu_write_freg(CPUState* cpu, int idx, uint32_t value) {
    cpu->fregs[idx & 0x1F] = value;
}

const char* cpu_reg_abi_name(int idx) { return abi_names[idx & 0x1F]; }

const char* cpu_freg_abi_name(int idx) { return fp_abi_names[idx & 0x1F]; }

static bool equals_ignore_case(const char* a, const char* b) {
    for (; *a && *b; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
    }
    return *a == *b;
}

/* "x12" / "f7": a prefix letter followed by a decimal number in 0..31 */
static int numbered_register(const char* name, char prefix) {
    if (tolower((unsigned char)name[0]) != prefix ||
        !isdigit((unsigned char)name[1])) {
        return -1;
    }
    char* end;
    long v = strtol(name + 1, &end, 10);
    if (*end == '\0' && v >= 0 && v < NUM_REGS) return (int)v;
    return -1;
}

int cpu_reg_index_from_name(const char* name) {
    if (!name || !*name) return -1;
    int n = numbered_register(name, 'x');
    if (n >= 0) return n;
    for (int i = 0; i < NUM_REGS; i++) {
        if (equals_ignore_case(name, abi_names[i])) return i;
    }
    /* fp is a common alias for s0 */
    if (equals_ignore_case(name, "fp")) return 8;
    return -1;
}

int cpu_freg_index_from_name(const char* name) {
    if (!name || !*name) return -1;
    int n = numbered_register(name, 'f');
    if (n >= 0) return n;
    for (int i = 0; i < NUM_REGS; i++) {
        if (equals_ignore_case(name, fp_abi_names[i])) return i;
    }
    return -1;
}

const char* cpu_status_str(CPUStatus status) {
    switch (status) {
        case CPU_RUNNING:
            return "RUNNING";
        case CPU_HALTED:
            return "HALTED";
        case CPU_ILLEGAL_INSTRUCTION:
            return "ILLEGAL_INSTRUCTION";
        case CPU_MEM_FAULT:
            return "MEM_FAULT";
        case CPU_ECALL_EXIT:
            return "ECALL_EXIT";
        default:
            return "UNKNOWN";
    }
}
