# Sieve of Eratosthenes over 0..99 in a byte array: count, sum and the
# largest of the primes below 100 (25 primes, sum 1060, largest 97).
#
# @expect s0=25 s1=1060 s2=97

    .data
composite:
    .word 0, 0, 0, 0, 0     # 100 bytes: composite[i] = 1 once i is crossed out
    .word 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0

    .text
main:
    la   a0, composite
    li   a1, 100
    li   t0, 2              # p
next_p:
    mul  t1, t0, t0         # start crossing out at p * p
    bge  t1, a1, sieve_done
    add  t2, a0, t0
    lbu  t3, 0(t2)
    bne  t3, zero, skip_p   # p already crossed out: not prime
    li   t4, 1
cross:
    add  t2, a0, t1
    sb   t4, 0(t2)
    add  t1, t1, t0
    blt  t1, a1, cross
skip_p:
    addi t0, t0, 1
    j    next_p
sieve_done:

    li   s0, 0
    li   s1, 0
    li   s2, 0
    li   t0, 2
collect:
    add  t2, a0, t0
    lbu  t3, 0(t2)
    bne  t3, zero, not_prime
    addi s0, s0, 1
    add  s1, s1, t0
    mv   s2, t0
not_prime:
    addi t0, t0, 1
    blt  t0, a1, collect

    li   a7, 10
    ecall
