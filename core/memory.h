#ifndef MEMORY_H
#define MEMORY_H

#include <stdint.h>

/* Error-code convention used across the whole codebase: no exceptions in C,
 * so every fallible function returns a status enum instead. Callers must
 * check it. Nothing in core/ or isa/ calls exit() -- only main.c/the CLI
 * decides whether a failure should end the program. */
typedef enum { MEM_OK = 0, MEM_ERR_OUT_OF_BOUNDS } MemStatus;

/* The simulated address space has two segments:
 *
 *   0x00000000 .. size-1          main memory: program, data, heap
 *   0xFFF00000 .. 0xFFFFFFFF      stack segment (top STACK_SEGMENT_SIZE bytes)
 *
 * sp resets to 0 like every other register. Since 0 == 2^32 (mod 2^32), the
 * first push (addi sp, sp, -16) lands at 0xFFFFFFF0, i.e. at the top of the
 * stack segment, so programs can use the stack without initialising sp.
 * Everything else is unmapped and faults with MEM_ERR_OUT_OF_BOUNDS. */
#define STACK_SEGMENT_SIZE (1u << 20) /* 1 MB */

typedef struct {
    uint8_t* data; /* main memory, `size` bytes */
    uint32_t size;
    uint8_t* stack; /* stack segment, `stack_size` bytes (0 if disabled) */
    uint32_t stack_size;
    uint32_t heap_break; /* current end of the sbrk heap */
} Memory;

/* returns 0 on success, -1 on alloc failure */
int memory_init(Memory* mem, uint32_t size_bytes);
void memory_free(Memory* mem);

/* Lowest address of the stack segment (2^32 - stack_size). */
uint32_t memory_stack_base(const Memory* mem);

/* All multi-byte accesses are little-endian, assembled/disassembled by hand
 * (rather than casting a uint32_t* onto the byte array) to avoid alignment
 * and strict-aliasing undefined behavior. Misaligned addresses are allowed;
 * an access must lie entirely inside one segment. */
MemStatus memory_read_byte(const Memory* mem, uint32_t addr, uint8_t* out);
MemStatus memory_read_half(const Memory* mem, uint32_t addr, uint16_t* out);
MemStatus memory_read_word(const Memory* mem, uint32_t addr, uint32_t* out);

MemStatus memory_write_byte(Memory* mem, uint32_t addr, uint8_t val);
MemStatus memory_write_half(Memory* mem, uint32_t addr, uint16_t val);
MemStatus memory_write_word(Memory* mem, uint32_t addr, uint32_t val);

#endif /* MEMORY_H */
