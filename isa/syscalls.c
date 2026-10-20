#include "syscalls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "exec.h"
#include "float_text.h"

/* ABI register numbers */
#define REG_A0 10
#define REG_A1 11
#define REG_A2 12
#define REG_A7 17
#define FREG_FA0 10

static void memory_fault(CPUState* cpu, uint32_t addr) {
    Fault f;
    fault_memory(&f, "ecall", addr);
    fault_apply(cpu, &f);
}

/* One line of stdin without the newline ("" at end of input). */
static void read_line(char* buf, size_t size) {
    if (!fgets(buf, (int)size, stdin)) {
        buf[0] = '\0';
        return;
    }
    buf[strcspn(buf, "\r\n")] = '\0';
}

static void print_string(CPUState* cpu, const Memory* mem, uint32_t addr) {
    for (;; addr++) {
        uint8_t c;
        if (memory_read_byte(mem, addr, &c) != MEM_OK) {
            memory_fault(cpu, addr);
            return;
        }
        if (c == '\0') return;
        putchar(c);
    }
}

/* Reads at most n - 1 characters (keeping the newline, like fgets) into
 * memory at addr and NUL-terminates them. */
static void read_string(CPUState* cpu, Memory* mem, uint32_t addr, int32_t n) {
    if (n < 1) return;
    char buf[4096];
    if (n > (int32_t)sizeof(buf)) n = (int32_t)sizeof(buf);
    if (!fgets(buf, n, stdin)) buf[0] = '\0';
    size_t len = strlen(buf);
    for (size_t i = 0; i <= len; i++) {
        if (memory_write_byte(mem, addr + (uint32_t)i, (uint8_t)buf[i]) !=
            MEM_OK) {
            memory_fault(cpu, addr + (uint32_t)i);
            return;
        }
    }
}

/* write(fd, buf, len): fd 1 is stdout, fd 2 stderr. Returns len or -1. */
static int32_t write_fd(CPUState* cpu, const Memory* mem, uint32_t fd,
                        uint32_t addr, uint32_t len) {
    FILE* out = fd == 1 ? stdout : fd == 2 ? stderr : NULL;
    if (!out) return -1;
    for (uint32_t i = 0; i < len; i++) {
        uint8_t c;
        if (memory_read_byte(mem, addr + i, &c) != MEM_OK) {
            memory_fault(cpu, addr + i);
            return -1;
        }
        fputc(c, out);
    }
    return (int32_t)len;
}

/* read(fd, buf, len) for fd 0 (stdin). Returns the byte count or -1. */
static int32_t read_fd(CPUState* cpu, Memory* mem, uint32_t fd, uint32_t addr,
                       uint32_t len) {
    if (fd != 0) return -1;
    uint32_t i = 0;
    for (; i < len; i++) {
        int c = getchar();
        if (c == EOF) break;
        if (memory_write_byte(mem, addr + i, (uint8_t)c) != MEM_OK) {
            memory_fault(cpu, addr + i);
            return -1;
        }
    }
    return (int32_t)i;
}

/* sbrk(n): grows the heap by n bytes (rounded up to a word) and returns the
 * old break, like RARS. */
static void sbrk(CPUState* cpu, Memory* mem, int32_t increment) {
    uint32_t old = mem->heap_break;
    int64_t grown = (int64_t)old + (((int64_t)increment + 3) & ~(int64_t)3);
    if (grown < 0 || grown > (int64_t)mem->size) {
        cpu->status = CPU_MEM_FAULT;
        cpu->fault_addr = old;
        snprintf(cpu->fault_msg, sizeof(cpu->fault_msg),
                 "sbrk(%d) exceeds main memory (break 0x%08x)", increment, old);
        return;
    }
    mem->heap_break = (uint32_t)grown;
    cpu_write_reg(cpu, REG_A0, old);
}

void syscall_ecall(CPUState* cpu, Memory* mem, DecodedInstr* instr) {
    (void)instr;
    uint32_t a0 = cpu_read_reg(cpu, REG_A0);
    uint32_t a1 = cpu_read_reg(cpu, REG_A1);
    uint32_t a2 = cpu_read_reg(cpu, REG_A2);
    uint32_t service = cpu_read_reg(cpu, REG_A7);
    char text[64];

    switch (service) {
        case 1: /* print int */
            printf("%d", (int32_t)a0);
            break;
        case 2: /* print float */
            float_to_text(cpu_read_freg(cpu, FREG_FA0), text, sizeof(text));
            fputs(text, stdout);
            cpu->fp_used = true;
            break;
        case 4: /* print string */
            print_string(cpu, mem, a0);
            break;
        case 5: /* read int (decimal; a line without a number reads as 0) */
            read_line(text, sizeof(text));
            cpu_write_reg(cpu, REG_A0, (uint32_t)strtol(text, NULL, 10));
            break;
        case 6: { /* read float */
            read_line(text, sizeof(text));
            float f = strtof(text, NULL);
            uint32_t bits;
            memcpy(&bits, &f, sizeof(bits));
            cpu_write_freg(cpu, FREG_FA0, bits);
            cpu->fp_used = true;
            break;
        }
        case 8: /* read string into a0, at most a1 - 1 characters */
            read_string(cpu, mem, a0, (int32_t)a1);
            break;
        case 9: /* sbrk */
            sbrk(cpu, mem, (int32_t)a0);
            break;
        case 10: /* exit */
            cpu->status = CPU_ECALL_EXIT;
            cpu->exit_code = 0;
            break;
        case 11: /* print char */
            putchar((int)(a0 & 0xFF));
            break;
        case 12: { /* read char */
            int c = getchar();
            cpu_write_reg(cpu, REG_A0, c == EOF ? 0xFFFFFFFFu : (uint32_t)c);
            break;
        }
        case 34: /* print int in hex */
            printf("0x%08x", a0);
            break;
        case 35: /* print int in binary */
            for (int bit = 31; bit >= 0; bit--) {
                putchar((a0 >> bit) & 1 ? '1' : '0');
            }
            break;
        case 36: /* print int as unsigned */
            printf("%u", a0);
            break;
        case 63: /* read(fd, buf, len) */
            cpu_write_reg(cpu, REG_A0, (uint32_t)read_fd(cpu, mem, a0, a1, a2));
            break;
        case 64: /* write(fd, buf, len) */
            cpu_write_reg(cpu, REG_A0,
                          (uint32_t)write_fd(cpu, mem, a0, a1, a2));
            break;
        case 93: /* exit with code */
            cpu->status = CPU_ECALL_EXIT;
            cpu->exit_code = (int32_t)a0;
            break;
        default:
            fprintf(stderr,
                    "[warning] unhandled ecall a7=%u at pc=0x%08x (ignored)\n",
                    service, cpu->pc);
            break;
    }
    fflush(stdout);
}
