# Doubly recursive Fibonacci, fib(15) = 610, with a global call counter in
# memory. fib(n) makes 2 * fib(n + 1) - 1 calls: 2 * 987 - 1 = 1973.
# Each frame saves ra, n and the first partial result.
#
# @expect s0=610 s1=1973 s2=55
# @rars yes

    .data
calls:
    .word 0

    .text
main:
    li   a0, 15
    call fib
    mv   s0, a0
    lw   s1, calls
    li   a0, 10
    call fib                # fib(10) = 55 (the counter keeps counting)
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
    call fib                # fib(n - 1)
    sw   a0, 4(sp)
    lw   a0, 8(sp)
    addi a0, a0, -2
    call fib                # fib(n - 2)
    lw   t1, 4(sp)
    add  a0, a0, t1
    lw   ra, 12(sp)
    addi sp, sp, 16
fib_ret:
    ret
