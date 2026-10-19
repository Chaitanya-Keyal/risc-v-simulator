#include "memory.h"

#include <stdlib.h>
#include <string.h>

#define ADDRESS_SPACE (1ull << 32)

int memory_init(Memory* mem, uint32_t size_bytes) {
    memset(mem, 0, sizeof(*mem));
    mem->data = (uint8_t*)calloc(1, size_bytes);
    if (!mem->data) return -1;
    mem->size = size_bytes;

    /* The stack segment only exists if it does not overlap main memory. */
    if ((uint64_t)size_bytes <= ADDRESS_SPACE - STACK_SEGMENT_SIZE) {
        mem->stack = (uint8_t*)calloc(1, STACK_SEGMENT_SIZE);
        if (!mem->stack) {
            free(mem->data);
            mem->data = NULL;
            return -1;
        }
        mem->stack_size = STACK_SEGMENT_SIZE;
    }
    return 0;
}

void memory_free(Memory* mem) {
    free(mem->data);
    free(mem->stack);
    memset(mem, 0, sizeof(*mem));
}

uint32_t memory_stack_base(const Memory* mem) {
    return (uint32_t)(ADDRESS_SPACE - mem->stack_size);
}

/* Host pointer to `len` bytes at `addr`, or NULL if they are not all inside
 * one segment. 64-bit arithmetic keeps addr + len from wrapping around. */
static uint8_t* locate(const Memory* mem, uint32_t addr, uint32_t len) {
    uint64_t end = (uint64_t)addr + len;
    if (end <= mem->size) return mem->data + addr;
    uint64_t base = ADDRESS_SPACE - mem->stack_size;
    if (mem->stack_size && addr >= base && end <= ADDRESS_SPACE) {
        return mem->stack + (addr - base);
    }
    return NULL;
}

MemStatus memory_read_byte(const Memory* mem, uint32_t addr, uint8_t* out) {
    const uint8_t* p = locate(mem, addr, 1);
    if (!p) return MEM_ERR_OUT_OF_BOUNDS;
    *out = p[0];
    return MEM_OK;
}

MemStatus memory_read_half(const Memory* mem, uint32_t addr, uint16_t* out) {
    const uint8_t* p = locate(mem, addr, 2);
    if (!p) return MEM_ERR_OUT_OF_BOUNDS;
    *out = (uint16_t)(p[0] | (p[1] << 8));
    return MEM_OK;
}

MemStatus memory_read_word(const Memory* mem, uint32_t addr, uint32_t* out) {
    const uint8_t* p = locate(mem, addr, 4);
    if (!p) return MEM_ERR_OUT_OF_BOUNDS;
    *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
    return MEM_OK;
}

MemStatus memory_write_byte(Memory* mem, uint32_t addr, uint8_t val) {
    uint8_t* p = locate(mem, addr, 1);
    if (!p) return MEM_ERR_OUT_OF_BOUNDS;
    p[0] = val;
    return MEM_OK;
}

MemStatus memory_write_half(Memory* mem, uint32_t addr, uint16_t val) {
    uint8_t* p = locate(mem, addr, 2);
    if (!p) return MEM_ERR_OUT_OF_BOUNDS;
    p[0] = (uint8_t)(val & 0xFF);
    p[1] = (uint8_t)((val >> 8) & 0xFF);
    return MEM_OK;
}

MemStatus memory_write_word(Memory* mem, uint32_t addr, uint32_t val) {
    uint8_t* p = locate(mem, addr, 4);
    if (!p) return MEM_ERR_OUT_OF_BOUNDS;
    p[0] = (uint8_t)(val & 0xFF);
    p[1] = (uint8_t)((val >> 8) & 0xFF);
    p[2] = (uint8_t)((val >> 16) & 0xFF);
    p[3] = (uint8_t)((val >> 24) & 0xFF);
    return MEM_OK;
}
