# Recursive factorial with a stack frame per call (ra and n saved).
# fact(10) = 3628800, fact(0) = 1, fact(12) = 479001600 (the largest that
# fits in 32 bits). Every register is 0 at reset, so main first points sp
# at the top of a block of words reserved in the data. Only results are
# checked: sp and ra hold addresses.
#
# @expect s0=3628800 s1=1 s2=479001600

    .data
stack:                      # 64 words; fact(12) nests 12 frames of 4
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
stack_top:

    .text
main:
    la   sp, stack_top
    li   a0, 10
    jal  ra, fact
    mv   s0, a0
    li   a0, 0
    jal  ra, fact
    mv   s1, a0
    li   a0, 12
    jal  ra, fact
    mv   s2, a0
    li   a7, 10
    ecall

# a0 = n! for n >= 0
fact:
    addi sp, sp, -16
    sw   ra, 12(sp)
    sw   a0, 8(sp)
    li   t0, 1
    bge  t0, a0, fact_base  # 0! = 1! = 1
    addi a0, a0, -1
    jal  ra, fact           # a0 = (n - 1)!
    lw   t1, 8(sp)          # n
    mul  a0, a0, t1
    j    fact_out
fact_base:
    li   a0, 1
fact_out:
    lw   ra, 12(sp)
    addi sp, sp, 16
    ret
