#ifndef RV32F_H
#define RV32F_H

/* Registers the F extension (single-precision floating point): flw/fsw,
 * the arithmetic and fused multiply-add instructions, sign injection,
 * min/max, comparisons, classification, conversions and moves. Arithmetic
 * follows IEEE 754-2008 as the RISC-V spec requires: correctly rounded in
 * all five rounding modes, canonical NaN results and sticky fflags. */
void register_rv32f(void);

#endif /* RV32F_H */
