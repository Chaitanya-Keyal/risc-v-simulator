# Doubly recursive Fibonacci, fib(15) = 610, with a global call counter in
# memory. fib(n) makes 2 * fib(n + 1) - 1 calls: 2 * 987 - 1 = 1973.
# Each frame saves ra, n and the first partial result. Every register is 0
# at reset, so main first points sp at the top of a block of words reserved
# in the data.
#
# @expect s0=610 s1=1973 s2=55

    .data
stack:                      # 64 words; fib(15) nests 14 frames of 4
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
stack_top:
calls:
    .word 0

    .text
main:
    la   sp, stack_top
    li   a0, 15
    jal  ra, fib
    mv   s0, a0
    la   t0, calls
    lw   s1, 0(t0)
    li   a0, 10
    jal  ra, fib            # fib(10) = 55 (the counter keeps counting)
    mv   s2, a0
    li   a7, 10
    ecall

# a0 = fib(a0), fib(0) = 0, fib(1) = 1
fib:
    la   t0, calls          # count this call
    lw   t1, 0(t0)
    addi t1, t1, 1
    sw   t1, 0(t0)
    li   t0, 2
    blt  a0, t0, fib_ret    # fib(0) = 0, fib(1) = 1
    addi sp, sp, -16
    sw   ra, 12(sp)
    sw   a0, 8(sp)
    addi a0, a0, -1
    jal  ra, fib            # fib(n - 1)
    sw   a0, 4(sp)
    lw   a0, 8(sp)
    addi a0, a0, -2
    jal  ra, fib            # fib(n - 2)
    lw   t1, 4(sp)
    add  a0, a0, t1
    lw   ra, 12(sp)
    addi sp, sp, 16
fib_ret:
    ret
