# Loops that leave early: a linear search that stops at the first element
# above a threshold, a loop with two exit conditions, a do-while that
# counts decimal digits, and a search through a 2-D array that breaks out
# of both loops at once.
#
# arr = 3 8 1 9 4 12 7 15 2 11: the first value > 10 is 12 at index 5
# digits of 0, 7, 42, 999, 1000, 123456 total 1+1+2+3+4+6 = 17
# 7 sits at row 1, column 2 of the 3x4 matrix 1..12
#
# @expect s0=5 s1=12 s2=5 s3=17 s4=1 s5=2 s6=7

    .data
arr:
    .word 3, 8, 1, 9, 4, 12, 7, 15, 2, 11
nums:
    .word 0, 7, 42, 999, 1000, 123456
matrix:
    .word 1, 2, 3, 4
    .word 5, 6, 7, 8
    .word 9, 10, 11, 12

    .text
main:
    # 1. index and value of the first element > 10
    la   t0, arr
    li   t1, 0              # index
    li   t2, 10             # length
    li   t3, 10             # threshold
search:
    bge  t1, t2, not_found  # exit 1: end of the array
    slli t4, t1, 2
    add  t4, t0, t4
    lw   t5, 0(t4)
    blt  t3, t5, found      # exit 2: found
    addi t1, t1, 1
    j    search
not_found:
    li   t1, -1
    li   t5, 0
found:
    mv   s0, t1
    mv   s1, t5

    # 2. how many elements come before the first one > 10 (while loop)
    li   s2, 0
count:
    slli t4, s2, 2
    add  t4, t0, t4
    lw   t5, 0(t4)
    blt  t3, t5, count_done
    addi s2, s2, 1
    blt  s2, t2, count
count_done:

    # 3. total number of decimal digits (do-while per number)
    la   t0, nums
    li   t1, 6
    li   s3, 0
    li   t6, 10
digits_next:
    lw   t2, 0(t0)
digits_loop:
    addi s3, s3, 1
    divu t2, t2, t6
    bne  t2, zero, digits_loop
    addi t0, t0, 4
    addi t1, t1, -1
    bne  t1, zero, digits_next

    # 4. first (row, column) holding 7, breaking out of both loops
    la   t0, matrix
    li   t1, 0              # row
    li   t3, 7              # target
rows:
    li   t2, 0              # column
cols:
    slli t4, t1, 2          # row * 4 ...
    add  t4, t4, t2         # ... + column
    slli t4, t4, 2          # byte offset
    add  t4, t0, t4
    lw   t5, 0(t4)
    beq  t5, t3, hit        # leaves both loops
    addi t2, t2, 1
    li   t6, 4
    blt  t2, t6, cols
    addi t1, t1, 1
    li   t6, 3
    blt  t1, t6, rows
    li   t1, -1
    li   t2, -1
hit:
    mv   s4, t1
    mv   s5, t2
    mv   s6, t5

    li   a7, 10
    ecall
