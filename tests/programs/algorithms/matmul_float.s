# 3x3 single-precision matrix multiply using fmadd.s for the inner
# product. Every value is a short binary fraction, so all products and
# sums are exact and the results do not depend on rounding.
#
#   C = [ -2 0 5.75 ; 4.125 -3.75 1 ; 1.5 5 11 ],  sum 22.625, trace 5.25
#
# @expect-freg fs0=5.25 fs1=22.625 fs2=5.75 fs3=4.125 fs4=-3.75
# @expect-fflags 0x00

    .data
A:
    .float 0.5, 1.0, -1.5
    .float 2.0, 0.25, 1.0
    .float -1.0, 3.0, 0.5
B:
    .float 1.0, -2.0, 0.5
    .float 0.5, 1.0, 4.0
    .float 2.0, 0.0, -1.0
C:
    .word 0, 0, 0
    .word 0, 0, 0
    .word 0, 0, 0

    .text
main:
    la   a0, A
    la   a1, B
    la   a2, C
    li   a3, 3
    li   t0, 0              # i
row:
    li   t1, 0              # j
col:
    fmv.w.x ft0, zero       # acc = 0
    li   t2, 0              # k
dot:
    li   t6, 3
    mul  t4, t0, t6         # A[i][k] at (i*3 + k) * 4
    add  t4, t4, t2
    slli t4, t4, 2
    add  t4, a0, t4
    flw  ft1, 0(t4)
    mul  t4, t2, t6         # B[k][j] at (k*3 + j) * 4
    add  t4, t4, t1
    slli t4, t4, 2
    add  t4, a1, t4
    flw  ft2, 0(t4)
    fmadd.s ft0, ft1, ft2, ft0
    addi t2, t2, 1
    blt  t2, a3, dot
    mul  t4, t0, t6
    add  t4, t4, t1
    slli t4, t4, 2
    add  t4, a2, t4
    fsw  ft0, 0(t4)
    addi t1, t1, 1
    blt  t1, a3, col
    addi t0, t0, 1
    blt  t0, a3, row

    flw  ft3, 0(a2)         # trace
    flw  ft4, 16(a2)
    flw  ft5, 32(a2)
    fadd.s fs0, ft3, ft4
    fadd.s fs0, fs0, ft5
    fmv.w.x fs1, zero       # sum of all nine
    li   t0, 0
total:
    slli t1, t0, 2
    add  t1, a2, t1
    flw  ft6, 0(t1)
    fadd.s fs1, fs1, ft6
    addi t0, t0, 1
    li   t2, 9
    blt  t0, t2, total
    flw  fs2, 8(a2)         # C[0][2]
    flw  fs3, 12(a2)        # C[1][0]
    flw  fs4, 16(a2)        # C[1][1]

    li   a7, 10
    ecall
