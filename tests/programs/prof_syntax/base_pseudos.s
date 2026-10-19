# Handout assembler conveniences: x-register names, an upper-case mnemonic,
# `fp` as an alias of s0 (x8), '//' comments, .globl, and the base
# pseudo-instructions nop, mv, j and ret, plus jal with an explicit rd.
#
# @expect x5=3 x6=6 x8=6 s1=9 a0=7
# @rars no

.globl main
.text
main:
    ADDI x5, x0, 3          // upper-case mnemonic, x names, '//' comment
    add  x6, x5, x5         # 6
    mv   fp, x6             # fp is s0, i.e. x8
    addi s1, s0, 3          # 9
    j    skip
    addi s1, s1, 100        // skipped
skip:
    nop
    jal  ra, func
    addi a7, zero, 10
    ecall

func:
    addi a0, zero, 7
    ret
