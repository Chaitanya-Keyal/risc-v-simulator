# A loaded value used two instructions later: the load is in WB when the
# consumer is in EX, so the forward unit takes it from MEM/WB without a
# stall. The stall unit waits one cycle, as for any producer at distance 2.
#
# forward: 0 stalls, 3 forwarded operands (la's addi, the load's base, t1).
# stall:   2 (la's addi) + 2 (the load's base) + 1 (t1) = 5 stalls.
#
# @expect t1=41 t2=42
# @expect-counters forward/* cycles=13 retired=9 stalls=0 forwards=3
# @expect-counters stall/*   cycles=18 retired=9 stalls=5 forwards=0
.text
.globl main
main:
    la   t0, value
    lw   t1, 0(t0)
    nop
    addi t2, t1, 1
    addi a7, x0, 10
    nop
    nop
    ecall
.data
value:
    .word 41
