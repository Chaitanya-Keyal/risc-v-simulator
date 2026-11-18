# Lab sheet 4, section 4: one loop, four guesses. The program is the sheet's
# (it shows the loop and elides the ending; printing the sum and exiting
# gives its 37 instructions). The bne runs T T T T T T T T T N.
# Cycles (mispredicts): not-taken 59 (9), btfn 43 (1), 1bit 45 (2), 2bit 45
# (2); lab sheet 2's pipeline 59; single-cycle 37.
#
# @expect t0=0 t1=55 a0=55 a7=10
# @expect-output "55"
.text
.globl main
main:
    addi t0, zero, 10
    addi t1, zero, 0
loop:
    add  t1, t1, t0
    addi t0, t0, -1
    bne  t0, zero, loop
    mv   a0, t1
    addi a7, zero, 1
    ecall
    addi a7, zero, 10
    ecall
