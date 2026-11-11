#ifndef ISA_REGISTRY_H
#define ISA_REGISTRY_H

/*
 * This is the single most important file in the system.
 *
 * The simulator does NOT hardcode a big switch/if-else ladder over opcodes.
 * Instead, every instruction (base RV32I and the M/F/Zicsr extensions) is a
 * struct registered into a shared table. The decoder looks instructions up
 * in this table by their bit pattern; the assembler and disassembler look
 * them up by mnemonic. All of them therefore share ONE source of truth about
 * what each instruction is.
 *
 * An entry describes four things:
 *   1. its encoding   (opcode, funct3, funct7, and a fixed rs2 field if any)
 *   2. its syntax     (the format, and which register file each operand uses)
 *   3. its datapath   (memory access, control transfer, functional unit)
 *   4. its behaviour  (a compute function, or a commit-time execute function)
 *
 * Splitting behaviour from the rest is what lets the same instruction run
 * on both the single-cycle model (core/executor.c) and the 5-stage pipeline
 * (pipeline/): the engine reads operands, calls compute(), does the memory
 * access and writes back, each in whatever stage it models.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cpu_state.h"
#include "memory.h"

/* funct3/funct7 value meaning "not part of this encoding" */
#define ANY (-1)

typedef enum {
    FMT_R,       /* rd, rs1, rs2                  e.g. add  a0, a1, a2      */
    FMT_I,       /* rd, rs1, imm                  e.g. addi a0, a1, 4       */
    FMT_I_LOAD,  /* rd, imm(rs1)                  e.g. lw   a0, 0(sp)       */
    FMT_I_JALR,  /* rd, imm(rs1)                  e.g. jalr ra, 0(t0)       */
    FMT_I_SHAMT, /* rd, rs1, shamt (uses funct7)  e.g. slli a0, a1, 3       */
    FMT_I_SYS,   /* no operands                   e.g. ecall                */
    FMT_S,       /* rs2, imm(rs1)                 e.g. sw   a0, 0(sp)       */
    FMT_B,       /* rs1, rs2, label               e.g. beq  a0, a1, foo     */
    FMT_U,       /* rd, imm                       e.g. lui  a0, 0x10000     */
    FMT_J,       /* rd, label                     e.g. jal  ra, foo         */
    FMT_R2,      /* rd, rs1 (rs2 field fixed)     e.g. fsqrt.s fa0, fa1     */
    FMT_R4,      /* rd, rs1, rs2, rs3             e.g. fmadd.s f0,f1,f2,f3  */
    FMT_CSR,     /* rd, csr, rs1                  e.g. csrrw t0, fcsr, t1   */
    FMT_CSR_I,   /* rd, csr, uimm5                e.g. csrrwi t0, frm, 1    */
    FMT_FENCE    /* [pred, succ]                  e.g. fence rw, rw         */
} InstrFormat;

/* Which register file an operand lives in */
typedef enum { REG_NONE = 0, REG_INT, REG_FP } RegClass;

typedef enum { MEM_NONE = 0, MEM_LOAD, MEM_STORE } MemAccess;

typedef enum { CTRL_NONE = 0, CTRL_BRANCH, CTRL_JAL, CTRL_JALR } ControlKind;

/* Functional units of the pipeline's EX stage (see pipeline/functional_units.c
 * for their latencies). The single-cycle model ignores this field. */
typedef enum {
    UNIT_INT = 0, /* integer ALU, address generation, branches, FP moves */
    UNIT_FP_ADD,  /* FP add/sub, compares, min/max, conversions */
    UNIT_MUL,     /* integer and FP multiply, fused multiply-add */
    UNIT_DIV,     /* integer and FP divide, FP square root */
    NUM_UNITS
} FuncUnit;

typedef struct {
    uint32_t opcode;
    uint32_t funct3; /* also the rounding mode (rm) of FP instructions */
    uint32_t funct7;
    uint32_t rd, rs1, rs2, rs3;
    int32_t imm; /* sign-extended immediate; for CSR formats the CSR number */
    uint32_t raw;
} DecodedInstr;

/* Inputs and outputs of an instruction's datapath work. The engine fills in
 * the inputs, compute() fills in the outputs, and the engine then does the
 * memory access / writeback / PC update the outputs ask for. */
typedef struct {
    /* inputs */
    uint32_t pc;
    int32_t imm;
    uint32_t rm; /* resolved rounding mode (never RM_DYN), FP only */
    uint32_t src1, src2, src3; /* operand values; FP operands are raw bits */

    /* outputs */
    uint32_t result;      /* value for rd (for loads: filled by the engine) */
    uint32_t addr;        /* effective address of a load/store */
    uint32_t store_value; /* value a store writes */
    bool taken;           /* control transfer happens ... */
    uint32_t target;      /* ... to this address */
    uint32_t fflags;      /* IEEE exception flags raised (FP only) */
} ExecCtx;

/* Pure datapath behaviour: no access to the CPU or memory. */
typedef void (*ComputeFn)(ExecCtx* x);

/* "Do everything" behaviour with full access to the machine, as in the
 * original single-cycle design. Instructions that use it (ecall, ebreak)
 * are serializing: the pipeline runs them when they commit, with every
 * older instruction finished. */
typedef void (*ExecuteFn)(CPUState* cpu, Memory* mem, DecodedInstr* instr);

/* Datapath behaviour that also reads and writes the CSRs (the Zicsr
 * instructions). It runs where compute() runs -- EX in the pipeline, so in
 * program order -- with its operands in x like compute() (forwarded in the
 * pipeline), and leaves rd's value in x->result. Returns false, having
 * changed nothing, if the access is illegal. */
typedef bool (*CsrFn)(CPUState* cpu, const DecodedInstr* d, ExecCtx* x);

typedef struct {
    const char* mnemonic;
    uint32_t opcode;
    int32_t funct3; /* ANY = don't care (always ANY when has_rm is set) */
    int32_t funct7; /* ANY = don't care */
    InstrFormat format;
    ExecuteFn execute; /* set exactly one of execute, compute and csr */
    ComputeFn compute;
    CsrFn csr;

    /* -- everything below is optional: zero means "the usual default" -- */
    bool match_rs2; /* the rs2 field is part of the opcode ... */
    uint32_t rs2;   /* ... and must equal this (fsqrt, fcvt, fmv, ebreak) */
    bool has_rm;    /* funct3 is a rounding mode (optional rm operand) */

    /* Register file of each operand. All REG_NONE = derive from the format
     * using integer registers (so base-style entries need not list them). */
    RegClass rd_class, rs1_class, rs2_class, rs3_class;

    MemAccess mem;     /* load or store */
    uint8_t mem_bytes; /* access size: 1, 2 or 4 */
    bool mem_signed;   /* sign-extend loaded value */
    ControlKind ctrl;  /* branch / jal / jalr */
    FuncUnit unit;     /* EX-stage functional unit */

    /* filled in by register_instruction(): (raw & mask) == match */
    uint32_t mask, match;
} InstructionHandler;

#define ISA_REGISTRY_MAX 256

void isa_registry_init(void);

/* Returns 0 on success, -1 if the table is full. Later registrations with
 * the same mnemonic are allowed (overriding a base handler is a valid, if
 * unusual, use case) -- decode lookups return the FIRST encoding match and
 * mnemonic lookups return the LAST mnemonic match, so a later registration
 * for the same mnemonic "wins" for the assembler. */
int register_instruction(InstructionHandler handler);

const InstructionHandler* isa_find_by_encoding(uint32_t raw);
const InstructionHandler* isa_find_by_mnemonic(const char* mnemonic);

int isa_registry_count(void);
const InstructionHandler* isa_registry_get(int index);

/* True if the instruction reads or writes the FP register file. */
bool isa_uses_fp(const InstructionHandler* h);

/* True if the instruction is executed at commit (ExecuteFn style). */
static inline bool isa_is_serializing(const InstructionHandler* h) {
    return h->execute != NULL;
}

#endif /* ISA_REGISTRY_H */
