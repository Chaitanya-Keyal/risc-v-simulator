# 4x4 integer matrix multiply C = A * B (row-major words, signed values),
# with the classic triple loop and computed addresses. Checked: the trace
# and sum of C, and two individual elements.
#
#   C = [ 4  3 -7 0 ; 20 -7 11 0 ; 5 7 5 1 ; 2 13 17 0 ]
#
# @expect s0=2 s1=74 s2=11 s3=2 s4=-7

    .data
A:
    .word 1, 2, 0, -1
    .word 3, -2, 4, 1
    .word 0, 1, 1, 2
    .word -3, 0, 2, 5
B:
    .word 2, -1, 0, 1
    .word 1, 3, -2, 0
    .word 4, 0, 1, -1
    .word 0, 2, 3, 1
C:
    .word 0, 0, 0, 0
    .word 0, 0, 0, 0
    .word 0, 0, 0, 0
    .word 0, 0, 0, 0

    .text
main:
    la   a0, A
    la   a1, B
    la   a2, C
    li   a3, 4              # n
    li   t0, 0              # i
row:
    li   t1, 0              # j
col:
    li   t3, 0              # acc
    li   t2, 0              # k
dot:
    slli t4, t0, 2          # A[i][k] at (i*4 + k) * 4
    add  t4, t4, t2
    slli t4, t4, 2
    add  t4, a0, t4
    lw   t5, 0(t4)
    slli t4, t2, 2          # B[k][j] at (k*4 + j) * 4
    add  t4, t4, t1
    slli t4, t4, 2
    add  t4, a1, t4
    lw   t6, 0(t4)
    mul  t5, t5, t6
    add  t3, t3, t5
    addi t2, t2, 1
    blt  t2, a3, dot
    slli t4, t0, 2          # C[i][j] = acc
    add  t4, t4, t1
    slli t4, t4, 2
    add  t4, a2, t4
    sw   t3, 0(t4)
    addi t1, t1, 1
    blt  t1, a3, col
    addi t0, t0, 1
    blt  t0, a3, row

    lw   t0, 0(a2)          # trace: C[0][0] + C[1][1] + C[2][2] + C[3][3]
    lw   t1, 20(a2)
    lw   t2, 40(a2)
    lw   t3, 60(a2)
    add  s0, t0, t1
    add  s0, s0, t2
    add  s0, s0, t3
    li   s1, 0              # sum of all 16 elements
    li   t0, 0
total:
    slli t1, t0, 2
    add  t1, a2, t1
    lw   t2, 0(t1)
    add  s1, s1, t2
    addi t0, t0, 1
    li   t3, 16
    blt  t0, t3, total
    lw   s2, 24(a2)         # C[1][2]
    lw   s3, 48(a2)         # C[3][0]
    lw   s4, 8(a2)          # C[0][2]

    li   a7, 10
    ecall
