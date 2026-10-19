# x0 always reads as zero: writes to it are discarded by every instruction
# class (ALU, load, lui, jal), and reading it after those writes gives 0.
#
# @expect a0=0 a1=0 a2=0 a3=0 a4=5 a5=1 s0=7
# @rars yes

    .data
word:
    .word 0x12345678

    .text
main:
    addi zero, zero, 5      # discarded
    li   t0, 9
    add  zero, t0, t0       # discarded
    lui  zero, 0x12345      # discarded
    la   t1, word
    lw   zero, 0(t1)        # the load happens, the write does not
    jal  zero, next         # a plain jump: no link register written
next:
    mv   a0, zero
    add  a1, zero, zero
    or   a2, zero, x0
    sub  a3, zero, zero
    addi a4, zero, 5        # zero as a source is fine
    sltu a5, zero, t0       # 0 < 9
    li   s0, 7
    add  s0, s0, zero       # adding zero changes nothing

    li   a7, 10
    ecall
