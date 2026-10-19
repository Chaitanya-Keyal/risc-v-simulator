#include "rv32i_base.h"

#include <stdio.h>

#include "isa_registry.h"
#include "syscalls.h"

/* ---- opcode constants (bits [6:0]) ---- */
#define OP_R 0x33
#define OP_IARITH 0x13
#define OP_LOAD 0x03
#define OP_STORE 0x23
#define OP_BRANCH 0x63
#define OP_JALR 0x67
#define OP_JAL 0x6F
#define OP_LUI 0x37
#define OP_AUIPC 0x17
#define OP_SYSTEM 0x73
#define OP_MISC_MEM 0x0F

/* Every compute function below is pure: it reads its operands from the
 * ExecCtx and writes its results back into it. Register reads/writes, the
 * memory access and the PC update are the engine's job (core/exec.c), which
 * is what lets the pipeline spread them over different stages. */

/* =======================  R-type  ======================= */

static void exec_add(ExecCtx* x) { x->result = x->src1 + x->src2; }
static void exec_sub(ExecCtx* x) { x->result = x->src1 - x->src2; }
static void exec_sll(ExecCtx* x) { x->result = x->src1 << (x->src2 & 0x1F); }
static void exec_slt(ExecCtx* x) {
    x->result = (int32_t)x->src1 < (int32_t)x->src2;
}
static void exec_sltu(ExecCtx* x) { x->result = x->src1 < x->src2; }
static void exec_xor(ExecCtx* x) { x->result = x->src1 ^ x->src2; }
static void exec_srl(ExecCtx* x) { x->result = x->src1 >> (x->src2 & 0x1F); }
static void exec_sra(ExecCtx* x) {
    x->result = (uint32_t)((int32_t)x->src1 >> (x->src2 & 0x1F));
}
static void exec_or(ExecCtx* x) { x->result = x->src1 | x->src2; }
static void exec_and(ExecCtx* x) { x->result = x->src1 & x->src2; }

/* =======================  I-type arithmetic  ======================= */
/* imm arrives already sign-extended by the decoder */

static void exec_addi(ExecCtx* x) { x->result = x->src1 + (uint32_t)x->imm; }
static void exec_slti(ExecCtx* x) { x->result = (int32_t)x->src1 < x->imm; }
static void exec_sltiu(ExecCtx* x) {
    x->result = x->src1 < (uint32_t)x->imm; /* compares as unsigned */
}
static void exec_xori(ExecCtx* x) { x->result = x->src1 ^ (uint32_t)x->imm; }
static void exec_ori(ExecCtx* x) { x->result = x->src1 | (uint32_t)x->imm; }
static void exec_andi(ExecCtx* x) { x->result = x->src1 & (uint32_t)x->imm; }
static void exec_slli(ExecCtx* x) { x->result = x->src1 << (x->imm & 0x1F); }
static void exec_srli(ExecCtx* x) { x->result = x->src1 >> (x->imm & 0x1F); }
static void exec_srai(ExecCtx* x) {
    x->result = (uint32_t)((int32_t)x->src1 >> (x->imm & 0x1F));
}

/* =======================  Loads / stores  ======================= */
/* Only the address is computed here. The access itself (size, sign or zero
 * extension) is described by the .mem fields of the registry entry. */

static void exec_load(ExecCtx* x) { x->addr = x->src1 + (uint32_t)x->imm; }
static void exec_store(ExecCtx* x) {
    x->addr = x->src1 + (uint32_t)x->imm;
    x->store_value = x->src2;
}

/* =======================  Branches  ======================= */
/* A branch reports whether it is taken and where to; the engine picks
 * between that target and pc + 4. */

static void branch_if(ExecCtx* x, bool condition) {
    x->taken = condition;
    x->target = x->pc + (uint32_t)x->imm;
}
static void exec_beq(ExecCtx* x) { branch_if(x, x->src1 == x->src2); }
static void exec_bne(ExecCtx* x) { branch_if(x, x->src1 != x->src2); }
static void exec_blt(ExecCtx* x) {
    branch_if(x, (int32_t)x->src1 < (int32_t)x->src2);
}
static void exec_bge(ExecCtx* x) {
    branch_if(x, (int32_t)x->src1 >= (int32_t)x->src2);
}
static void exec_bltu(ExecCtx* x) { branch_if(x, x->src1 < x->src2); }
static void exec_bgeu(ExecCtx* x) { branch_if(x, x->src1 >= x->src2); }

/* =======================  Jumps / upper immediate  ======================= */

static void exec_jal(ExecCtx* x) {
    x->result = x->pc + 4; /* return address */
    x->taken = true;
    x->target = x->pc + (uint32_t)x->imm;
}
static void exec_jalr(ExecCtx* x) {
    x->result = x->pc + 4;
    x->taken = true;
    x->target = (x->src1 + (uint32_t)x->imm) & ~1u; /* LSB cleared per spec */
}
static void exec_lui(ExecCtx* x) { x->result = (uint32_t)x->imm; }
static void exec_auipc(ExecCtx* x) { x->result = x->pc + (uint32_t)x->imm; }

/* =======================  System / ordering  ======================= */

/* fence orders memory accesses between harts and devices. With one hart, no
 * caches and in-order memory access it has nothing to do. */
static void exec_fence(ExecCtx* x) { (void)x; }

/* ebreak would trap to a debugger; with none attached it stops the machine. */
static void exec_ebreak(CPUState* c, Memory* m, DecodedInstr* i) {
    (void)m;
    (void)i;
    c->status = CPU_HALTED;
    snprintf(c->fault_msg, sizeof(c->fault_msg), "ebreak at pc=0x%08x", c->pc);
}

/* =======================  Registration  ======================= */

// clang-format off
static const InstructionHandler rv32i[] = {
    /* mnemonic, opcode, funct3, funct7, format, execute, compute */
    {"add",  OP_R, 0x0, 0x00, FMT_R, NULL, exec_add},
    {"sub",  OP_R, 0x0, 0x20, FMT_R, NULL, exec_sub},
    {"sll",  OP_R, 0x1, 0x00, FMT_R, NULL, exec_sll},
    {"slt",  OP_R, 0x2, 0x00, FMT_R, NULL, exec_slt},
    {"sltu", OP_R, 0x3, 0x00, FMT_R, NULL, exec_sltu},
    {"xor",  OP_R, 0x4, 0x00, FMT_R, NULL, exec_xor},
    {"srl",  OP_R, 0x5, 0x00, FMT_R, NULL, exec_srl},
    {"sra",  OP_R, 0x5, 0x20, FMT_R, NULL, exec_sra},
    {"or",   OP_R, 0x6, 0x00, FMT_R, NULL, exec_or},
    {"and",  OP_R, 0x7, 0x00, FMT_R, NULL, exec_and},

    {"addi",  OP_IARITH, 0x0, ANY,  FMT_I,       NULL, exec_addi},
    {"slti",  OP_IARITH, 0x2, ANY,  FMT_I,       NULL, exec_slti},
    {"sltiu", OP_IARITH, 0x3, ANY,  FMT_I,       NULL, exec_sltiu},
    {"xori",  OP_IARITH, 0x4, ANY,  FMT_I,       NULL, exec_xori},
    {"ori",   OP_IARITH, 0x6, ANY,  FMT_I,       NULL, exec_ori},
    {"andi",  OP_IARITH, 0x7, ANY,  FMT_I,       NULL, exec_andi},
    {"slli",  OP_IARITH, 0x1, 0x00, FMT_I_SHAMT, NULL, exec_slli},
    {"srli",  OP_IARITH, 0x5, 0x00, FMT_I_SHAMT, NULL, exec_srli},
    {"srai",  OP_IARITH, 0x5, 0x20, FMT_I_SHAMT, NULL, exec_srai},

    {"lb",  OP_LOAD, 0x0, ANY, FMT_I_LOAD, NULL, exec_load,
     .mem = MEM_LOAD, .mem_bytes = 1, .mem_signed = true},
    {"lh",  OP_LOAD, 0x1, ANY, FMT_I_LOAD, NULL, exec_load,
     .mem = MEM_LOAD, .mem_bytes = 2, .mem_signed = true},
    {"lw",  OP_LOAD, 0x2, ANY, FMT_I_LOAD, NULL, exec_load,
     .mem = MEM_LOAD, .mem_bytes = 4},
    {"lbu", OP_LOAD, 0x4, ANY, FMT_I_LOAD, NULL, exec_load,
     .mem = MEM_LOAD, .mem_bytes = 1},
    {"lhu", OP_LOAD, 0x5, ANY, FMT_I_LOAD, NULL, exec_load,
     .mem = MEM_LOAD, .mem_bytes = 2},

    {"sb", OP_STORE, 0x0, ANY, FMT_S, NULL, exec_store,
     .mem = MEM_STORE, .mem_bytes = 1},
    {"sh", OP_STORE, 0x1, ANY, FMT_S, NULL, exec_store,
     .mem = MEM_STORE, .mem_bytes = 2},
    {"sw", OP_STORE, 0x2, ANY, FMT_S, NULL, exec_store,
     .mem = MEM_STORE, .mem_bytes = 4},

    {"beq",  OP_BRANCH, 0x0, ANY, FMT_B, NULL, exec_beq,  .ctrl = CTRL_BRANCH},
    {"bne",  OP_BRANCH, 0x1, ANY, FMT_B, NULL, exec_bne,  .ctrl = CTRL_BRANCH},
    {"blt",  OP_BRANCH, 0x4, ANY, FMT_B, NULL, exec_blt,  .ctrl = CTRL_BRANCH},
    {"bge",  OP_BRANCH, 0x5, ANY, FMT_B, NULL, exec_bge,  .ctrl = CTRL_BRANCH},
    {"bltu", OP_BRANCH, 0x6, ANY, FMT_B, NULL, exec_bltu, .ctrl = CTRL_BRANCH},
    {"bgeu", OP_BRANCH, 0x7, ANY, FMT_B, NULL, exec_bgeu, .ctrl = CTRL_BRANCH},

    {"jal",   OP_JAL,   ANY, ANY, FMT_J,      NULL, exec_jal, .ctrl = CTRL_JAL},
    {"jalr",  OP_JALR,  0x0, ANY, FMT_I_JALR, NULL, exec_jalr,
     .ctrl = CTRL_JALR},
    {"lui",   OP_LUI,   ANY, ANY, FMT_U,      NULL, exec_lui},
    {"auipc", OP_AUIPC, ANY, ANY, FMT_U,      NULL, exec_auipc},

    /* ecall and ebreak differ only in bits 24:20 (imm[4:0]) */
    {"ecall",  OP_SYSTEM, 0x0, 0x00, FMT_I_SYS, syscall_ecall, NULL,
     .match_rs2 = true, .rs2 = 0},
    {"ebreak", OP_SYSTEM, 0x0, 0x00, FMT_I_SYS, exec_ebreak, NULL,
     .match_rs2 = true, .rs2 = 1},
    {"fence",   OP_MISC_MEM, 0x0, ANY, FMT_FENCE, NULL, exec_fence},
    {"fence.i", OP_MISC_MEM, 0x1, ANY, FMT_FENCE, NULL, exec_fence},
};
// clang-format on

void register_rv32i_base(void) {
    for (unsigned i = 0; i < sizeof(rv32i) / sizeof(rv32i[0]); i++) {
        register_instruction(rv32i[i]);
    }
}
