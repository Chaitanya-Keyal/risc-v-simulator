# Subnormal (denormal) numbers: values below FLT_MIN = 2^-126 with reduced
# precision, down to the smallest subnormal 2^-149 (bits 0x00000001).
# Underflow (UF) is raised only when a tiny result is also inexact.
# (Tininess is detected after rounding: see underflow_tininess.s.)
# Flags of each operation are packed 8 bits at a time into a2 and a3.
#
#   2^-149 * 2     = 0x00000002  exact
#   FLT_MIN / 2    = 0x00400000  exact
#   FLT_MIN / 3    = 0x002aaaab  UF + NX (0x03)
#   2^-149 / 2     = +0          UF + NX (a tie, rounded to even = 0)
#   0.5 * (3 * 2^-149) = 0x00000002  UF + NX (a tie, rounded to even)
#   2^-149 + 2^-149 = 0x00000002  exact
#   FLT_MIN - 2^-149 = 0x007fffff  exact
#   sqrt(2^-148) = 2^-74 = 0x1a800000 exact; fcvt.w.s(subnormal) = 0, NX
#
# @expect-freg fs0=0x00000002 fs1=0x00400000 fs2=0x002aaaab fs3=0.0
# @expect-freg fs5=0x00000002 fs6=0x00000002 fs7=0x007fffff
# @expect-freg fs8=0x1a800000
# @expect s0=0 a2=0x00000303 a3=0x00030000 a4=0x01
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .word 0x00000001        # 0: 2^-149
    .word 0x00800000        # 4: FLT_MIN
    .word 0x007fffff        # 8: largest subnormal
    .word 0x00000003        # 12: 3 * 2^-149
    .word 0x00000002        # 16: 2^-148
    .float 2.0, 3.0, 0.5    # 20, 24, 28

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 2^-149
    flw  ft1, 4(t0)         # FLT_MIN
    flw  ft2, 8(t0)         # largest subnormal
    flw  ft4, 12(t0)        # 3 * 2^-149
    flw  ft5, 16(t0)        # 2^-148
    flw  ft6, 20(t0)        # 2.0
    flw  ft7, 24(t0)        # 3.0
    flw  ft8, 28(t0)        # 0.5
    li   a2, 0
    li   a3, 0

    fmul.s fs0, ft0, ft6    # 2^-149 * 2
    frflags t1
    fsflags zero
    or   a2, a2, t1
    fdiv.s fs1, ft1, ft6    # FLT_MIN / 2
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    fdiv.s fs2, ft1, ft7    # FLT_MIN / 3
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    fdiv.s fs3, ft0, ft6    # 2^-149 / 2
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1

    fmul.s fs5, ft8, ft4    # 1.5 * 2^-149, a tie
    frflags t1
    fsflags zero
    or   a3, a3, t1
    fadd.s fs6, ft0, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    fsub.s fs7, ft1, ft0
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1

    fsqrt.s fs8, ft5        # exact
    frflags s0
    fcvt.w.s t2, ft2        # rounds to 0, inexact
    frflags a4
    fsflags zero

    li   a7, 10
    ecall
