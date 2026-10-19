# fcvt.w.s (float -> signed int) in the default rne mode. Out-of-range
# inputs saturate and raise invalid (0x10): NaN and anything >= 2^31 give
# 0x7fffffff, anything < -2^31 gives 0x80000000. In-range inexact inputs
# raise inexact (0x01). The flags of each conversion are packed 8 bits at a
# time into a2, a3 and a4 (first conversion in the highest byte).
#
#   3.7 -> 4 (NX)         -3.7 -> -4 (NX)       1e10 -> 0x7fffffff (NV)
#   -1e10 -> 0x80000000   NaN -> 0x7fffffff     +inf -> 0x7fffffff
#   -inf -> 0x80000000    0x4effffff -> 2147483520 exactly
#   2^31 -> 0x7fffffff (NV)    -2^31 -> 0x80000000 exactly (no flag)
#
# @expect s0=4 s1=-4 s2=0x7fffffff s3=0x80000000 s4=0x7fffffff s5=0x7fffffff
# @expect s6=0x80000000 s7=2147483520 s8=0x7fffffff s9=0x80000000
# @expect a2=0x01011010 a3=0x10101000 a4=0x1000
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .float 3.7, -3.7, 1e10, -1e10
    .word  0x7fc00000       # 16: NaN
    .word  0x7f800000       # 20: +inf
    .word  0xff800000       # 24: -inf
    .word  0x4effffff       # 28: 2147483520.0, the largest float below 2^31
    .word  0x4f000000       # 32: 2^31
    .word  0xcf000000       # 36: -2^31

    .text
main:
    la   t0, vals
    li   a2, 0
    li   a3, 0
    li   a4, 0
    flw  ft0, 0(t0)
    fcvt.w.s s0, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 4(t0)
    fcvt.w.s s1, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 8(t0)
    fcvt.w.s s2, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 12(t0)
    fcvt.w.s s3, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 16(t0)
    fcvt.w.s s4, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 20(t0)
    fcvt.w.s s5, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 24(t0)
    fcvt.w.s s6, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 28(t0)
    fcvt.w.s s7, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 32(t0)
    fcvt.w.s s8, ft0
    frflags t1
    fsflags zero
    slli a4, a4, 8
    or   a4, a4, t1
    flw  ft0, 36(t0)
    fcvt.w.s s9, ft0
    frflags t1
    fsflags zero
    slli a4, a4, 8
    or   a4, a4, t1

    li   a7, 10
    ecall
