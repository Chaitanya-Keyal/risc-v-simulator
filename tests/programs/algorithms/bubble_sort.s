# Bubble sort of ten signed words in place, counting swaps (equal to the
# number of inversions, 30). Checked: the smallest and largest element, a
# position-weighted checksum sum(a[i] * (i + 1)) of the sorted array (it
# only comes out as 1934 if every element is in its place), the swap count
# and an is-sorted flag.
#
# sorted: -45 -3 0 7 11 12 22 25 64 90
#
# @expect s0=-45 s1=90 s2=1934 s3=30 s4=1
# @rars yes

    .data
arr:
    .word 64, -3, 25, 12, 22, 11, 90, 0, -45, 7

    .text
main:
    la   a0, arr
    li   a1, 10             # n
    li   s3, 0              # swaps
    addi t0, a1, -1         # passes left: n - 1
pass:
    li   t1, 0              # j
    mv   t2, a0             # &a[j]
inner:
    lw   t3, 0(t2)
    lw   t4, 4(t2)
    ble  t3, t4, no_swap    # signed compare
    sw   t4, 0(t2)
    sw   t3, 4(t2)
    addi s3, s3, 1
no_swap:
    addi t1, t1, 1
    addi t2, t2, 4
    blt  t1, t0, inner
    addi t0, t0, -1
    bgtz t0, pass

    lw   s0, 0(a0)
    lw   s1, 36(a0)
    li   s2, 0              # weighted checksum
    li   s4, 1              # sorted flag
    li   t1, 0
check:
    slli t2, t1, 2
    add  t2, a0, t2
    lw   t3, 0(t2)
    addi t5, t1, 1
    mul  t6, t3, t5
    add  s2, s2, t6
    li   t6, 9
    bge  t1, t6, check_next # the last element has no successor
    lw   t4, 4(t2)
    ble  t3, t4, check_next
    li   s4, 0
check_next:
    addi t1, t1, 1
    blt  t1, a1, check

    li   a7, 10
    ecall
