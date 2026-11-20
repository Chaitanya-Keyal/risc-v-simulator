# The f registers go through the same hazard unit as the x registers.
#
#   lui  t0            (la)
#   addi t0, t0, lo    t0 from EX/MEM
#   flw  ft0, 0(t0)    t0 from EX/MEM
#   flw  ft1, 4(t0)    t0 from MEM/WB
#   fadd.s ft2, ft0, ft1   ft1 was loaded just before: 1 stall, then ft1
#                          from MEM/WB (ft0 is in the register file by then)
#   fmul.s ft3, ft2, ft2   both operands from EX/MEM
#   fmv.x.w a1, ft3        ft3 from EX/MEM
#
# forward: 1 stall, 7 forwarded operands: 11 + 4 + 1 = 16 cycles.
# stall:   2 (addi) + 2 (first flw) + 0 (second flw: its base is written)
#          + 2 (fadd) + 2 (fmul) + 2 (fmv) = 10 stalls: 25 cycles.
#
# 1.5 + 2.5 = 4.0, and 4.0 x 4.0 = 16.0 = 0x41800000, both exact.
#
# @expect a1=0x41800000
# @expect-freg ft2=4.0 ft3=16.0
# @expect-fflags 0
# @expect-counters forward/* cycles=16 retired=11 stalls=1 forwards=7
# @expect-counters stall/*   cycles=25 retired=11 stalls=10 forwards=0
.text
.globl main
main:
    la    t0, values
    flw   ft0, 0(t0)
    flw   ft1, 4(t0)
    fadd.s ft2, ft0, ft1
    fmul.s ft3, ft2, ft2
    fmv.x.w a1, ft3
    addi  a7, x0, 10
    nop
    nop
    ecall
.data
values:
    .float 1.5, 2.5
