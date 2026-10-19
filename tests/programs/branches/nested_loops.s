# Branch-predictor workload: three nested counted loops (10 x 5 x 3) whose
# backward branches are taken all but once per loop instance, with a
# data-dependent if inside the inner body ((i + j + k) even).
#
# @expect s0=150 s1=75 s2=50 s3=10
# @rars yes

    .text
main:
    li   s0, 0              # inner iterations
    li   s1, 0              # iterations with i + j + k even
    li   s2, 0              # middle iterations
    li   s3, 0              # outer iterations
    li   t0, 0              # i
outer:
    li   t1, 0              # j
middle:
    li   t2, 0              # k
inner:
    addi s0, s0, 1
    add  t3, t0, t1
    add  t3, t3, t2
    andi t3, t3, 1
    bnez t3, odd            # alternates in a data-dependent way
    addi s1, s1, 1
odd:
    addi t2, t2, 1
    li   t4, 3
    blt  t2, t4, inner
    addi s2, s2, 1
    addi t1, t1, 1
    li   t4, 5
    blt  t1, t4, middle
    addi s3, s3, 1
    addi t0, t0, 1
    li   t4, 10
    blt  t0, t4, outer

    li   a7, 10
    ecall
