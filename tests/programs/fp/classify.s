# fclass.s sets exactly one of ten bits describing its operand:
#   bit 0 -inf     bit 1 negative normal  bit 2 negative subnormal  bit 3 -0
#   bit 4 +0       bit 5 positive subnormal  bit 6 positive normal  bit 7 +inf
#   bit 8 signaling NaN   bit 9 quiet NaN
# s0-s9 classify one value of each kind; s10 ORs them all (0x3ff); s11
# and a0-a4 check boundary cases: FLT_MAX, the largest subnormal, FLT_MIN,
# and NaNs with the sign bit set (still NaNs, sign ignored).
#
# @expect s0=1 s1=2 s2=4 s3=8 s4=16 s5=32 s6=64 s7=128 s8=256 s9=512
# @expect s10=0x3ff s11=64 a0=32 a1=64 a2=512 a3=256 a4=2
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .word 0xff800000        # -inf
    .word 0xbf800000        # -1.0
    .word 0x80000001        # smallest negative subnormal
    .word 0x80000000        # -0.0
    .word 0x00000000        # +0.0
    .word 0x00000001        # smallest positive subnormal
    .word 0x3f800000        # 1.0
    .word 0x7f800000        # +inf
    .word 0x7f800001        # signaling NaN
    .word 0x7fc00000        # quiet NaN
    .word 0x7f7fffff        # FLT_MAX
    .word 0x007fffff        # largest subnormal
    .word 0x00800000        # FLT_MIN (smallest normal)
    .word 0xffc00000        # quiet NaN, sign set
    .word 0xff800001        # signaling NaN, sign set
    .word 0xff7fffff        # -FLT_MAX

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)
    fclass.s s0, ft0
    flw  ft0, 4(t0)
    fclass.s s1, ft0
    flw  ft0, 8(t0)
    fclass.s s2, ft0
    flw  ft0, 12(t0)
    fclass.s s3, ft0
    flw  ft0, 16(t0)
    fclass.s s4, ft0
    flw  ft0, 20(t0)
    fclass.s s5, ft0
    flw  ft0, 24(t0)
    fclass.s s6, ft0
    flw  ft0, 28(t0)
    fclass.s s7, ft0
    flw  ft0, 32(t0)
    fclass.s s8, ft0
    flw  ft0, 36(t0)
    fclass.s s9, ft0
    or   s10, s0, s1
    or   s10, s10, s2
    or   s10, s10, s3
    or   s10, s10, s4
    or   s10, s10, s5
    or   s10, s10, s6
    or   s10, s10, s7
    or   s10, s10, s8
    or   s10, s10, s9

    flw  ft0, 40(t0)
    fclass.s s11, ft0
    flw  ft0, 44(t0)
    fclass.s a0, ft0
    flw  ft0, 48(t0)
    fclass.s a1, ft0
    flw  ft0, 52(t0)
    fclass.s a2, ft0
    flw  ft0, 56(t0)
    fclass.s a3, ft0
    flw  ft0, 60(t0)
    fclass.s a4, ft0

    li   a7, 10
    ecall
