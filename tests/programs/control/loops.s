# Loop shapes: a triangular double loop (inner bound depends on the outer
# index), a triple loop, a count-down do-while, and a backward/forward `j`.
#
# s0 = inner iterations of for i in 0..9: for j in 0..i      = 55
# s1 = sum of j over those iterations = sum of i(i+1)/2      = 165
# s2 = iterations of three nested 4-trip loops               = 64
# s3 = do-while from 7 down to 1, summing                    = 28
# s4 = 3 after jumping over one instruction forward
#
# @expect s0=55 s1=165 s2=64 s3=28 s4=3

    .text
main:
    li   s0, 0
    li   s1, 0
    li   t0, 0              # i
outer:
    li   t1, 0              # j
inner:
    addi s0, s0, 1
    add  s1, s1, t1
    addi t1, t1, 1
    bge  t0, t1, inner      # j <= i
    addi t0, t0, 1
    li   t2, 10
    blt  t0, t2, outer

    li   s2, 0
    li   t0, 4
loop_a:
    li   t1, 4
loop_b:
    li   t2, 4
loop_c:
    addi s2, s2, 1
    addi t2, t2, -1
    bne  t2, zero, loop_c
    addi t1, t1, -1
    bne  t1, zero, loop_b
    addi t0, t0, -1
    bne  t0, zero, loop_a

    li   s3, 0
    li   t0, 7
dowhile:
    add  s3, s3, t0
    addi t0, t0, -1
    blt  zero, t0, dowhile

    li   s4, 1
    j    skip
    li   s4, 100            # jumped over
skip:
    addi s4, s4, 2

    li   a7, 10
    ecall
