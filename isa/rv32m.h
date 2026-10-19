#ifndef RV32M_H
#define RV32M_H

/* Registers the M extension: mul, mulh, mulhsu, mulhu, div, divu, rem,
 * remu. Division never traps: the results for a zero divisor and for
 * INT32_MIN / -1 are the ones the RISC-V spec defines. */
void register_rv32m(void);

#endif /* RV32M_H */
