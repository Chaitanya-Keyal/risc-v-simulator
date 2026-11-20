# Branch-predictor workload: correlated branches. Over 200 iterations, with
# x = i & 1 and y = (i >> 1) & 1, several branches test the same or related
# conditions, so the outcome of one tells the next. A predictor that keeps
# one entry per branch cannot use that: to it each of them is a short
# periodic pattern (period 2 for x, period 4 for x && y and for x || y).
#   if (x) s0 += 1;  if (x) s1 += 2;  if (x && y) s2 += 1;  if (x || y) s3 += 1
#
# @expect s0=100 s1=200 s2=50 s3=150

    .text
main:
    li   s0, 0
    li   s1, 0
    li   s2, 0
    li   s3, 0
    li   t0, 0              # i
loop:
    andi t1, t0, 1          # x
    srli t2, t0, 1
    andi t2, t2, 1          # y
    beq  t1, zero, b1
    addi s0, s0, 1
b1:
    beq  t1, zero, b2       # same condition as the branch above
    addi s1, s1, 2
b2:
    beq  t1, zero, b3       # x && y
    beq  t2, zero, b3
    addi s2, s2, 1
b3:
    bne  t1, zero, yes4     # x || y
    beq  t2, zero, b4
yes4:
    addi s3, s3, 1
b4:
    addi t0, t0, 1
    li   t3, 200
    blt  t0, t3, loop

    li   a7, 10
    ecall
