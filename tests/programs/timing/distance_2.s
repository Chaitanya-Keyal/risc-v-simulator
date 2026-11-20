# A result used two instructions later.
#
#   addi t0, x0, 5     IF ID EX MEM WB
#   nop                   IF ID EX MEM WB
#   addi t1, t0, 1           IF ID EX MEM WB    its EX is the producer's WB
#
# forward: no stall; t0 comes from the MEM/WB latch (1 forwarded operand).
# stall:   the producer is in MEM when the consumer is in ID: 1 cycle.
# none:    the consumer still reads the old t0.
#
# @expect t0=5 t1=6
# @expect-counters forward/* cycles=11 retired=7 stalls=0 forwards=1
# @expect-counters stall/*   cycles=12 retired=7 stalls=1 forwards=0
# @expect-counters none/*    cycles=11 retired=7 stalls=0 forwards=0
.text
.globl main
main:
    addi t0, x0, 5
    nop
    addi t1, t0, 1
    addi a7, x0, 10
    nop
    nop
    ecall
