# fcvt.wu.s (float -> unsigned int). The result saturates to 0xffffffff
# for NaN and values >= 2^32, and to 0 for values that round below 0, with
# invalid (0x10). A negative input that rounds to 0 is valid: -0.3 gives 0
# with only inexact. Flags are packed 8 bits at a time into a2, a3, a4.
# (Fractional negatives that are invalid, like -3.7, are in
# fcvt_invalid_flags.s: RARS 1.6 raises inexact on top of invalid there.)
#
#   3.7 -> 4 (NX)    -4.0 -> 0 (NV)    -0.3 -> 0 (NX)    -1.0 -> 0 (NV)
#   4e9 -> 4000000000 exactly    5e9 -> 0xffffffff (NV)  NaN -> 0xffffffff (NV)
#   -inf -> 0 (NV)    +inf -> 0xffffffff (NV)    -0.0 -> 0 (no flag)
#
# @expect s0=4 s1=0 s2=0 s3=0 s4=4000000000 s5=0xffffffff s6=0xffffffff
# @expect s7=0 s8=0xffffffff s9=0
# @expect a2=0x01100110 a3=0x00101010 a4=0x1000
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .float 3.7, -4.0, -0.3, -1.0, 4e9, 5e9
    .word  0x7fc00000       # 24: NaN
    .word  0xff800000       # 28: -inf
    .word  0x7f800000       # 32: +inf
    .word  0x80000000       # 36: -0.0

    .text
main:
    la   t0, vals
    li   a2, 0
    li   a3, 0
    li   a4, 0
    flw  ft0, 0(t0)
    fcvt.wu.s s0, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 4(t0)
    fcvt.wu.s s1, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 8(t0)
    fcvt.wu.s s2, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 12(t0)
    fcvt.wu.s s3, ft0
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 16(t0)
    fcvt.wu.s s4, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 20(t0)
    fcvt.wu.s s5, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 24(t0)
    fcvt.wu.s s6, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 28(t0)
    fcvt.wu.s s7, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 32(t0)
    fcvt.wu.s s8, ft0
    frflags t1
    fsflags zero
    slli a4, a4, 8
    or   a4, a4, t1
    flw  ft0, 36(t0)
    fcvt.wu.s s9, ft0
    frflags t1
    fsflags zero
    slli a4, a4, 8
    or   a4, a4, t1

    li   a7, 10
    ecall
