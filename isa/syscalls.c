#include "syscalls.h"

#include <math.h>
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

/* ------------------------------------------------------------------ */
/* Input that can be read twice (see syscalls_record_input)           */
/* ------------------------------------------------------------------ */

static struct {
    bool recording;
    char* buf; /* what the program has read while recording */
    size_t len, cap;
    size_t replay_pos, replay_len; /* replaying buf[0 .. replay_len) */
    bool last_replayed;            /* where in_getc's last char came from */
} input;

void syscalls_record_input(void) {
    input.recording = true;
    input.len = 0;
}

void syscalls_replay_input(void) {
    input.recording = false;
    input.replay_pos = 0;
    input.replay_len = input.len;
}

static int in_getc(void) {
    int c;
    input.last_replayed = input.replay_pos < input.replay_len;
    if (input.last_replayed) {
        c = (unsigned char)input.buf[input.replay_pos++];
    } else {
        c = getchar();
    }
    if (input.recording && c != EOF) {
        if (input.len == input.cap) {
            size_t cap = input.cap ? input.cap * 2 : 256;
            char* grown = realloc(input.buf, cap);
            if (!grown) return c; /* cannot record: a replay would differ */
            input.buf = grown;
            input.cap = cap;
        }
        input.buf[input.len++] = (char)c;
    }
    return c;
}

/* Puts back the character in_getc() just returned. */
static void in_ungetc(int c) {
    if (c == EOF) return;
    if (input.recording && input.len > 0) input.len--;
    if (input.last_replayed) {
        input.replay_pos--;
    } else {
        ungetc(c, stdin);
    }
}

/* Reads one whole line of stdin the way RARS does (Java's readLine): the
 * line ends at "\n", "\r\n" or a lone "\r", and the terminator is dropped.
 * Returns it NUL-terminated in a malloc'ed buffer that the caller frees,
 * with its length in *len, or NULL (and *len = 0) at the end of input. If
 * memory runs out, the rest of the line is discarded (NULL if nothing could
 * be allocated). */
static char* read_line(size_t* len) {
    *len = 0;
    int c = in_getc();
    if (c == EOF) return NULL;
    size_t cap = 64;
    char* line = malloc(cap);
    if (!line) return NULL;
    for (; c != EOF && c != '\n' && c != '\r'; c = in_getc()) {
        if (*len + 1 == cap) {
            char* grown = realloc(line, cap * 2);
            if (!grown) continue;
            line = grown;
            cap *= 2;
        }
        line[(*len)++] = (char)c;
    }
    if (c == '\r' && (c = in_getc()) != '\n') in_ungetc(c);
    line[*len] = '\0';
    return line;
}

/* Where the number in a read int or read float line starts: RARS parses the
 * line after Java's trim(), which strips every character up to the space
 * (NUL and the other control characters too, not only C whitespace). What
 * follows the number does not matter to strtol and strtof. "" at the end
 * of input. */
static const char* number_text(const char* line, size_t len) {
    if (!line) return "";
    size_t i = 0;
    while (i < len && (unsigned char)line[i] <= ' ') i++;
    return line + i;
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

/* Stores one byte for a syscall. Returns false (after raising the memory
 * fault) if addr is not mapped. */
static bool store_byte(CPUState* cpu, Memory* mem, uint32_t addr, uint8_t c) {
    if (memory_write_byte(mem, addr, c) == MEM_OK) return true;
    memory_fault(cpu, addr);
    return false;
}

/* Reads one line into memory at addr the way RARS does: with max = size - 1
 * (as a 32-bit int), the first max characters of the line (the rest is
 * discarded), then a newline if the line was shorter, then a NUL. If max < 0
 * a line is still consumed but nothing is stored, not even the NUL. The end
 * of input reads as an empty line. */
static void read_string(CPUState* cpu, Memory* mem, uint32_t addr,
                        uint32_t size) {
    int32_t max = (int32_t)(size - 1);
    bool add_nul = max >= 0;
    if (max < 0) max = 0;
    size_t len;
    char* line = read_line(&len);
    size_t count = len < (size_t)max ? len : (size_t)max;
    bool ok = true;
    for (size_t i = 0; ok && i < count; i++) {
        ok = store_byte(cpu, mem, addr++, (uint8_t)line[i]);
    }
    if (ok && count < (size_t)max) ok = store_byte(cpu, mem, addr++, '\n');
    if (ok && add_nul) store_byte(cpu, mem, addr, '\0');
    free(line);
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
        int c = in_getc();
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
    char* line;
    size_t len;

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
            line = read_line(&len);
            cpu_write_reg(cpu, REG_A0,
                          (uint32_t)strtol(number_text(line, len), NULL, 10));
            free(line);
            break;
        case 6: { /* read float */
            line = read_line(&len);
            float f = strtof(number_text(line, len), NULL);
            free(line);
            uint32_t bits;
            memcpy(&bits, &f, sizeof(bits));
            /* Java's parseFloat has a single NaN, also for "-NaN" */
            if (isnan(f)) bits = 0x7FC00000u;
            cpu_write_freg(cpu, FREG_FA0, bits);
            cpu->fp_used = true;
            break;
        }
        case 8: /* read string into a0, at most a1 - 1 characters */
            read_string(cpu, mem, a0, a1);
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
        case 12: { /* read char: the first of a line, '\n' if it is empty */
            line = read_line(&len);
            uint32_t c = len ? (uint8_t)line[0] : '\n';
            cpu_write_reg(cpu, REG_A0, line ? c : 0xFFFFFFFFu);
            free(line);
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
