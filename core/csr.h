#ifndef CSR_H
#define CSR_H

/* Control and status registers (Zicsr) and rounding-mode names.
 *
 * The CSRs implemented are the ones a user-level RV32F program can touch:
 *   0x001 fflags, 0x002 frm, 0x003 fcsr       (read/write, views of fcsr)
 *   0xC00 cycle, 0xC01 time, 0xC02 instret    (read-only counters, low 32)
 *   0xC80 cycleh, 0xC81 timeh, 0xC82 instreth (read-only counters, high 32)
 * "time" reports the cycle count: the simulator has no wall clock. */

#include <stdbool.h>
#include <stdint.h>

#include "cpu_state.h"

#define CSR_FFLAGS 0x001
#define CSR_FRM 0x002
#define CSR_FCSR 0x003

/* CSR number for a name, or -1. */
int csr_from_name(const char* name);

/* Name of a CSR number, or NULL if not implemented. */
const char* csr_name(uint32_t csr);

/* Reads a CSR. Returns false if it does not exist. */
bool csr_read(const CPUState* cpu, uint32_t csr, uint32_t* value);

/* Writes a CSR. Returns false if it does not exist or is read-only. */
bool csr_write(CPUState* cpu, uint32_t csr, uint32_t value);

/* True for fflags/frm/fcsr. */
bool csr_is_fp(uint32_t csr);

/* Rounding mode for an assembly name (rne, rtz, rdn, rup, rmm, dyn), or -1;
 * and the name of a mode (NULL for the reserved values 5 and 6). */
int rounding_mode_from_name(const char* name);
const char* rounding_mode_name(uint32_t rm);

#endif /* CSR_H */
