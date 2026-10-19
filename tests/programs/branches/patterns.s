# Branch-predictor workload: branches with periodic outcome patterns over
# 100 iterations: taken every other time (period 2), every third time
# (period 3, tracked with a counter that wraps), and every fourth time.
# A 2-bit counter mispredicts the period-2 branch often; a history-based
# predictor (gshare) can learn all three. Only the counts are checked.
#
# @expect s0=50 s1=50 s2=34 s3=25 s4=100
# @rars yes

    .text
main:
    li   s0, 0              # odd i
    li   s1, 0              # even i
    li   s2, 0              # i % 3 == 0
    li   s3, 0              # i % 4 == 0
    li   s4, 0              # iterations
    li   t0, 0              # i
    li   t1, 0              # i % 3, kept as a wrapping counter
loop:
    andi t2, t0, 1
    beqz t2, is_even        # period 2
    addi s0, s0, 1
    j    p3
is_even:
    addi s1, s1, 1
p3:
    bnez t1, not3           # period 3
    addi s2, s2, 1
not3:
    addi t1, t1, 1
    li   t3, 3
    bne  t1, t3, no_wrap
    li   t1, 0
no_wrap:
    andi t2, t0, 3
    bnez t2, not4           # period 4
    addi s3, s3, 1
not4:
    addi s4, s4, 1
    addi t0, t0, 1
    li   t3, 100
    blt  t0, t3, loop

    li   a7, 10
    ecall
