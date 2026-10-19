# Walking a word array two ways: a moving pointer, and an index scaled by
# 4 with slli. Also tracks the minimum and maximum with signed branches.
#
# @expect s0=15 s1=15 s2=9 s3=-6 s4=10
# @rars yes

    .data
arr:
    .word 3, -1, 4, 1, -5, 9, 2, -6, 5, 3
len:
    .word 10

    .text
main:
    la   t0, arr
    lw   s4, len            # element count (load from a label)
    # 1. pointer walk
    mv   t1, t0             # p = arr
    li   t2, 0              # i = 0
    li   s0, 0              # sum
loop1:
    lw   t3, 0(t1)
    add  s0, s0, t3
    addi t1, t1, 4
    addi t2, t2, 1
    blt  t2, s4, loop1

    # 2. scaled index, with min and max
    li   t2, 0
    li   s1, 0
    lw   s2, 0(t0)          # max = arr[0]
    lw   s3, 0(t0)          # min = arr[0]
loop2:
    slli t4, t2, 2          # byte offset = i * 4
    add  t4, t0, t4
    lw   t3, 0(t4)
    add  s1, s1, t3
    ble  t3, s2, not_max
    mv   s2, t3
not_max:
    bge  t3, s3, not_min
    mv   s3, t3
not_min:
    addi t2, t2, 1
    bne  t2, s4, loop2

    li   a7, 10
    ecall
