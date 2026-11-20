# The third source of a fused multiply-add is a source like the other two:
# here it is the one that was loaded just before, and it causes the
# load-use stall.
#
#   flw ft0 / flw ft1 / flw ft2 / fmadd.s ft3, ft0, ft1, ft2
#
# forward: 1 stall. Forwarded: la's addi (1), the three loads' base (from
#          EX/MEM, MEM/WB, and none for the third, which is three behind
#          the addi) (2), ft2 from MEM/WB after the stall (1). ft1's load
#          writes back in the cycle after the stall, the one in which the
#          fmadd.s reads its registers again in ID, so ft1 (like ft0) comes
#          from the register file. Then fmv.x.w takes ft3 from EX/MEM (1):
#          5 in all.
#          11 instructions retire: 11 + 4 + 1 = 16 cycles.
#
# 2.0 x 3.0 + 4.0 = 10.0 = 0x41200000, exact.
#
# @expect a1=0x41200000
# @expect-fflags 0
# @expect-counters forward/* cycles=16 retired=11 stalls=1 forwards=5
.text
.globl main
main:
    la    t0, values
    flw   ft0, 0(t0)
    flw   ft1, 4(t0)
    flw   ft2, 8(t0)
    fmadd.s ft3, ft0, ft1, ft2
    fmv.x.w a1, ft3
    addi  a7, x0, 10
    nop
    nop
    ecall
.data
values:
    .float 2.0, 3.0, 4.0
