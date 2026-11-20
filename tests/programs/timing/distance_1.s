# A result used by the very next instruction.
#
#   addi t0, x0, 5     IF ID EX MEM WB
#   addi t1, t0, 1        IF ID EX MEM WB    its EX is the producer's MEM
#
# forward: no stall; t0 comes from the EX/MEM latch (1 forwarded operand).
# stall:   the consumer waits in ID while the producer is in EX and in MEM
#          (2 cycles), then reads the register file in the cycle the
#          producer writes it.
# none:    the consumer reads the old t0 (0), so t1 ends as 1, not 6.
#
# @expect t0=5 t1=6
# @expect-counters forward/* cycles=10 retired=6 stalls=0 forwards=1
# @expect-counters stall/*   cycles=12 retired=6 stalls=2 forwards=0
# @expect-counters none/*    cycles=10 retired=6 stalls=0 forwards=0
.text
.globl main
main:
    addi t0, x0, 5
    addi t1, t0, 1
    addi a7, x0, 10
    nop
    nop
    ecall
