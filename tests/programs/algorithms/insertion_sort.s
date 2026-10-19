# Insertion sort of eight words with duplicates, counting element shifts
# (equal to the number of inversions, 15). Checked through a
# position-weighted checksum of the result and a few elements.
#
# sorted: 1 2 2 3 5 5 7 9
#
# @expect s0=199 s1=15 s2=1 s3=9 s4=3
# @rars yes

    .data
arr:
    .word 5, 2, 9, 2, 7, 1, 5, 3

    .text
main:
    la   a0, arr
    li   a1, 8
    li   s1, 0              # shifts
    li   t0, 1              # i
outer:
    slli t1, t0, 2
    add  t1, a0, t1
    lw   t2, 0(t1)          # key = a[i]
    addi t3, t0, -1         # j = i - 1
shift:
    bltz t3, place
    slli t4, t3, 2
    add  t4, a0, t4
    lw   t5, 0(t4)
    ble  t5, t2, place      # stable: stop at an equal element
    sw   t5, 4(t4)          # a[j + 1] = a[j]
    addi s1, s1, 1
    addi t3, t3, -1
    j    shift
place:
    addi t4, t3, 1
    slli t4, t4, 2
    add  t4, a0, t4
    sw   t2, 0(t4)          # a[j + 1] = key
    addi t0, t0, 1
    blt  t0, a1, outer

    li   s0, 0
    li   t0, 0
sum:
    slli t1, t0, 2
    add  t1, a0, t1
    lw   t2, 0(t1)
    addi t3, t0, 1
    mul  t3, t2, t3
    add  s0, s0, t3
    addi t0, t0, 1
    blt  t0, a1, sum
    lw   s2, 0(a0)          # 1
    lw   s3, 28(a0)         # 9
    lw   s4, 12(a0)         # 3

    li   a7, 10
    ecall
