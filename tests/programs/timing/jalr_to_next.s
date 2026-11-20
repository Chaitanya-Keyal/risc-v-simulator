# A jalr whose target is the instruction after it. IF fetched exactly that
# instruction, so nothing is on a wrong path: the jalr is counted, but it
# is not a redirect.
#
# 9 instructions retire. forward: la's addi takes t0 from EX/MEM (1
# forwarded operand), 9 + 4 = 13 cycles. stall: la's addi waits 2 cycles.
#
# @expect-counters forward/* cycles=13 retired=9 stalls=0 forwards=1
# @expect-counters stall/*   cycles=15 retired=9 stalls=2 forwards=0
# @expect-counters */* jalr=1 jal=0 branches=0 redirects=0 squashed=0
.text
.globl main
main:
    la   t0, next
    nop
    nop
    jalr x0, 0(t0)
next:
    addi a7, x0, 10
    nop
    nop
    ecall
