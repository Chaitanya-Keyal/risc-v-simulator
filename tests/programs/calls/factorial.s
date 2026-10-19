# Recursive factorial with a stack frame per call (ra and n saved).
# fact(10) = 3628800, fact(0) = 1, fact(12) = 479001600 (the largest that
# fits in 32 bits). Only results are checked: sp and ra are layout-specific.
#
# @expect s0=3628800 s1=1 s2=479001600
# @rars yes

    .text
main:
    li   a0, 10
    call fact
    mv   s0, a0
    li   a0, 0
    call fact
    mv   s1, a0
    li   a0, 12
    call fact
    mv   s2, a0
    li   a7, 10
    ecall

# a0 = n! for n >= 0
fact:
    addi sp, sp, -16
    sw   ra, 12(sp)
    sw   a0, 8(sp)
    li   t0, 1
    ble  a0, t0, fact_base  # 0! = 1! = 1
    addi a0, a0, -1
    call fact               # a0 = (n - 1)!
    lw   t1, 8(sp)          # n
    mul  a0, a0, t1
    j    fact_out
fact_base:
    li   a0, 1
fact_out:
    lw   ra, 12(sp)
    addi sp, sp, 16
    ret
