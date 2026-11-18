# Lab sheet 4, section 7: a forward branch that alternates T N T N T N T N,
# which no per-branch history can learn. Reconstructed from the sheet's
# description and tables (50 instructions, 16 branches, 4 jal).
# Cycles (mispredicts): not-taken 76 (11), btfn 64 (5), 1bit 74 (10), 2bit
# 74 (10); lab sheet 2's pipeline 84 (it pays for every jal); single-cycle 50.
#
# @expect t0=0 s1=4 s2=4 a0=8 a7=10
# @expect-output "8"
.text
.globl main
main:
    addi t0, zero, 8        # 8 iterations, counting down
loop:
    andi t2, t0, 1
    beq  t2, zero, even     # forward branch: T N T N T N T N
    addi s1, s1, 1          # odd count
    j    join
even:
    addi s2, s2, 1          # even count
join:
    addi t0, t0, -1
    bne  t0, zero, loop     # loop branch: 7 x T, then N
    add  a0, s1, s2
    addi a7, zero, 1
    ecall
    addi a7, zero, 10
    ecall
