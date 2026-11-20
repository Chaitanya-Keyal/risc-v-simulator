# A loaded value used by the next instruction: the one hazard forwarding
# cannot remove. The value exists only at the end of the load's MEM, which
# is the cycle the consumer would be in EX.
#
#   lui  t0            (la is lui + addi)
#   addi t0, t0, lo    t0 from EX/MEM
#   lw   t1, 0(t0)     t0 from EX/MEM
#   addi t2, t1, 1     1 stall, then t1 from MEM/WB
#
# forward: 1 stall, 3 forwarded operands: 8 + 4 + 1 = 13 cycles.
# stall:   each of the three consumers follows its producer directly and
#          waits 2 cycles: 6 stalls, 8 + 4 + 6 = 18 cycles.
#
# @expect t1=41 t2=42
# @expect-counters forward/* cycles=13 retired=8 stalls=1 forwards=3
# @expect-counters stall/*   cycles=18 retired=8 stalls=6 forwards=0
# @expect-counters none/*    cycles=12 retired=8 stalls=0 forwards=0
.text
.globl main
main:
    la   t0, value
    lw   t1, 0(t0)
    addi t2, t1, 1
    addi a7, x0, 10
    nop
    nop
    ecall
.data
value:
    .word 41
