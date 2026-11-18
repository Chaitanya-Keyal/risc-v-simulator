# Lab sheet 4, section 6: an inner loop of 3 iterations run 4 times, where a
# 1-bit predictor misses on every exit and every re-entry. Reconstructed
# from the sheet's description and tables (52 instructions, 16 branches).
# Cycles (mispredicts): not-taken 78 (11), btfn 66 (5), 1bit 76 (10), 2bit
# 70 (7); lab sheet 2's pipeline 78; single-cycle 52.
#
# @expect s0=0 s1=24 t0=0 a7=10
.text
.globl main
main:
    addi s0, zero, 4        # outer loop: 4 passes
    addi s1, zero, 0        # sum
outer:
    addi t0, zero, 3        # inner loop: 3 iterations per pass
inner:
    add  s1, s1, t0
    addi t0, t0, -1
    bne  t0, zero, inner    # inner branch: T T N, four times over
    addi s0, s0, -1
    bne  s0, zero, outer    # outer branch: T T T N
    addi a7, zero, 10
    ecall
