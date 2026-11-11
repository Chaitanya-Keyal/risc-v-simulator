#include "executor.h"

#include "decoder.h"
#include "exec.h"
#include "isa_registry.h"

CPUStatus execute_cycle(CPUState* cpu, Memory* mem) {
    if (cpu->status != CPU_RUNNING) return cpu->status;
    Fault fault;

    /* 1. Fetch */
    uint32_t raw;
    if (memory_read_word(mem, cpu->pc, &raw) != MEM_OK) {
        fault_fetch(&fault, cpu->pc);
        fault_apply(cpu, &fault);
        return cpu->status;
    }

    /* 2. Decode (an unknown word or an invalid rounding mode is illegal) */
    DecodedInstr instr;
    const InstructionHandler* h;
    if (decode_instruction(raw, &instr, &h) != DECODE_OK) {
        fault_illegal(&fault, raw, cpu->pc);
        fault_apply(cpu, &fault);
        return cpu->status;
    }
    uint32_t rm;
    if (!exec_rounding_mode(cpu, h, &instr, &rm)) {
        fault_rounding_mode(&fault, raw, cpu->pc);
        fault_apply(cpu, &fault);
        return cpu->status;
    }

    /* Default: fall through to the next instruction. Taken branches and
     * jumps overwrite cpu->next_pc. */
    cpu->next_pc = cpu->pc + 4;

    if (isa_is_serializing(h)) {
        /* ecall, ebreak: the handler does all the work itself */
        exec_commit_serializing(cpu, mem, h, &instr);
    } else {
        /* 3. Execute, 4. memory access, 5. write back */
        ExecCtx x = exec_begin(&instr, cpu->pc, rm);
        exec_read_operands(cpu, h, &instr, &x);
        if (!exec_execute(cpu, h, &instr, &x, &fault)) {
            fault_apply(cpu, &fault);
        } else if (exec_memory_access(mem, h, &x) != MEM_OK) {
            fault_memory(&fault, h->mnemonic, x.addr);
            fault_apply(cpu, &fault);
        } else {
            exec_commit(cpu, h, &instr, &x);
            if (x.taken) cpu->next_pc = x.target;
        }
    }

    if (cpu->status == CPU_RUNNING) cpu->pc = cpu->next_pc;
    cpu->cycle_count++;
    return cpu->status;
}
