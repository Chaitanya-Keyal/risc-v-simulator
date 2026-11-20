# Collatz sequence from 27: halve even numbers, map odd n to 3n + 1, until
# 1. It takes 111 steps and peaks at 9232. Also checks the total number of
# steps for every start value 1..10 (0+1+7+2+5+8+16+3+19+6 = 67).
#
# @expect s0=111 s1=9232 s2=67

    .text
main:
    li   a0, 27
    jal  ra, collatz
    mv   s0, a0
    mv   s1, a1

    li   s2, 0
    li   s3, 1
all:
    mv   a0, s3
    jal  ra, collatz
    add  s2, s2, a0
    addi s3, s3, 1
    li   t0, 10
    bge  t0, s3, all

    li   a7, 10
    ecall

# a0 = steps from a0 down to 1, a1 = the largest value reached
collatz:
    mv   t0, a0             # n
    li   a0, 0              # steps
    mv   a1, t0             # peak
    li   t2, 1
c_loop:
    beq  t0, t2, c_done
    andi t1, t0, 1
    bne  t1, zero, c_odd
    srli t0, t0, 1          # even: n / 2
    j    c_step
c_odd:
    slli t1, t0, 1          # odd: 3n + 1
    add  t0, t0, t1
    addi t0, t0, 1
c_step:
    addi a0, a0, 1
    bgeu a1, t0, c_loop
    mv   a1, t0
    j    c_loop
c_done:
    ret
