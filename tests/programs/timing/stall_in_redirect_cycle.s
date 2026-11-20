# A stall that would hold a wrong-path instruction is not a stall.
#
#   addi t2, x0, 7        in MEM when the branch is in EX
#   bne  t0, x0, target   taken, mispredicted by every predictor
#   addi t3, t2, 1        wrong path: in ID when the branch is in EX
#
# In that cycle the stall unit sees the instruction in ID read t2, which
# the instruction in MEM writes, and asks for a stall. But the branch
# redirects in the same cycle and squashes the instruction in ID: there is
# nothing left to hold, and no stall is counted.
#
# 9 instructions retire: 9 + 4 + 2 = 15 cycles with either hazard unit.
#
# @expect t2=7 t3=0
# @expect-counters stall/*   cycles=15 retired=9 stalls=0 redirects=1 squashed=2
# @expect-counters forward/* cycles=15 retired=9 stalls=0 redirects=1 squashed=2
.text
.globl main
main:
    addi t0, x0, 1
    nop
    nop
    addi t2, x0, 7
    bne  t0, x0, target
    addi t3, t2, 1          # wrong path
    nop                     # wrong path
target:
    addi a7, x0, 10
    nop
    nop
    ecall
