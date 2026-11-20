# Calling convention: a function that uses every callee-saved register
# (s0-s11) saves and restores them, so the caller's values survive. The
# function also calls a helper (nested call), so it must save ra too.
# sum_squares(n) = 1^2 + ... + n^2: sum_squares(10) = 385, (5) = 55.
# Every register is 0 at reset, so main first points sp at the top of a
# block of words reserved in the data.
#
# @expect a0=385 a1=55 s0=100 s1=101 s2=102 s3=103 s4=104 s5=105
# @expect s6=106 s7=107 s8=108 s9=109 s10=110 s11=111

    .data
stack:                      # 32 words; sum_squares needs one frame of 16
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
stack_top:

    .text
main:
    la   sp, stack_top
    li   s0, 100
    li   s1, 101
    li   s2, 102
    li   s3, 103
    li   s4, 104
    li   s5, 105
    li   s6, 106
    li   s7, 107
    li   s8, 108
    li   s9, 109
    li   s10, 110
    li   s11, 111
    li   a0, 10
    jal  ra, sum_squares
    mv   t6, a0
    li   a0, 5
    jal  ra, sum_squares
    mv   a1, a0
    mv   a0, t6
    li   a7, 10
    ecall

# a0 = sum of k*k for k = 1..a0, clobbering (and restoring) s0-s11
sum_squares:
    addi sp, sp, -64
    sw   ra, 60(sp)
    sw   s0, 56(sp)
    sw   s1, 52(sp)
    sw   s2, 48(sp)
    sw   s3, 44(sp)
    sw   s4, 40(sp)
    sw   s5, 36(sp)
    sw   s6, 32(sp)
    sw   s7, 28(sp)
    sw   s8, 24(sp)
    sw   s9, 20(sp)
    sw   s10, 16(sp)
    sw   s11, 12(sp)
    mv   s0, a0             # n
    li   s1, 0              # sum
    li   s2, 1              # k
    li   s3, 0              # trash the rest on purpose
    li   s4, -1
    li   s5, -1
    li   s6, -1
    li   s7, -1
    li   s8, -1
    li   s9, -1
    li   s10, -1
    li   s11, -1
ss_loop:
    blt  s0, s2, ss_done
    mv   a0, s2
    jal  ra, square         # nested call
    add  s1, s1, a0
    addi s2, s2, 1
    j    ss_loop
ss_done:
    mv   a0, s1
    lw   ra, 60(sp)
    lw   s0, 56(sp)
    lw   s1, 52(sp)
    lw   s2, 48(sp)
    lw   s3, 44(sp)
    lw   s4, 40(sp)
    lw   s5, 36(sp)
    lw   s6, 32(sp)
    lw   s7, 28(sp)
    lw   s8, 24(sp)
    lw   s9, 20(sp)
    lw   s10, 16(sp)
    lw   s11, 12(sp)
    addi sp, sp, 64
    ret

# a0 = a0 * a0 (a leaf: no frame needed)
square:
    mul  a0, a0, a0
    ret
