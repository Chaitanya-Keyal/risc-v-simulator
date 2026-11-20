# ecall reads a7 (which service) and a0 (its argument) like any other
# instruction reads its sources, so it forwards and stalls like one.
#
#   addi a0, x0, 42
#   addi a7, x0, 1
#   ecall              a7 at distance 1, a0 at distance 2: prints 42
#   addi a7, x0, 10
#   ecall              a7 at distance 1 (a0 is long written): exits
#
# forward: no stalls; forwarded: a7 and a0 for the first ecall, a7 for
#          the second = 3.
# stall:   2 cycles for each ecall (its a7 is written right before it)
#          = 4 stalls: 5 + 4 + 4 = 13 cycles.
#
# @expect a0=42 a7=10
# @expect-output "42"
# @expect-counters forward/* cycles=9  retired=5 stalls=0 forwards=3
# @expect-counters stall/*   cycles=13 retired=5 stalls=4 forwards=0
.text
.globl main
main:
    addi a0, x0, 42
    addi a7, x0, 1
    ecall
    addi a7, x0, 10
    ecall
