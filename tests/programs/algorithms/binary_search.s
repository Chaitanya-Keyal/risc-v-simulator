# Binary search in a sorted array of 16 odd numbers (1, 3, ..., 31),
# returning the index or -1. Searched: both ends, the middle, and three
# absent keys (inside, below and above the range).
#
# @expect s0=0 s1=15 s2=8 s3=-1 s4=-1 s5=-1

    .data
sorted:
    .word 1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31

    .text
main:
    li   a1, 1
    jal  ra, bsearch
    mv   s0, a0
    li   a1, 31
    jal  ra, bsearch
    mv   s1, a0
    li   a1, 17
    jal  ra, bsearch
    mv   s2, a0
    li   a1, 4
    jal  ra, bsearch
    mv   s3, a0
    li   a1, 0
    jal  ra, bsearch
    mv   s4, a0
    li   a1, 32
    jal  ra, bsearch
    mv   s5, a0

    li   a7, 10
    ecall

# a0 = index of a1 in `sorted`, or -1
bsearch:
    la   t0, sorted
    li   t1, 0              # lo
    li   t2, 15             # hi
bs_loop:
    blt  t2, t1, bs_missing
    add  t3, t1, t2
    srai t3, t3, 1          # mid
    slli t4, t3, 2
    add  t4, t0, t4
    lw   t5, 0(t4)
    beq  t5, a1, bs_found
    blt  t5, a1, bs_right
    addi t2, t3, -1         # key is left of mid
    j    bs_loop
bs_right:
    addi t1, t3, 1          # key is right of mid
    j    bs_loop
bs_found:
    mv   a0, t3
    ret
bs_missing:
    li   a0, -1
    ret
