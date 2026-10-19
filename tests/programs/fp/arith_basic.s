# Basic single-precision arithmetic in the default rounding mode (frm = 0,
# round to nearest, ties to even): fadd fsub fmul fdiv fsqrt, plus the
# special results inf, NaN and signed zero. Results that are not exact
# decimals are given as IEEE-754 bit patterns.
#
#   1/3       = 0x3eaaaaab (inexact)    sqrt(2)  = 0x3fb504f3 (inexact)
#   0.1 + 0.2 = 0x3e99999a (inexact)    1.1*1.1  = 0x3f9ae148 (inexact)
#
# @expect-freg fs0=3.75 fs1=-2.5 fs2=-6.0 fs3=0x3eaaaaab fs4=0x3fb504f3
# @expect-freg fs5=4.0 fs6=-0.0 fs7=0x3e99999a fs8=0x3f9ae148 fs9=2.5
# @expect-freg fs10=0.0 fs11=7.0
# @expect-fflags 0x01
# @rars yes

    .data
vals:
    .float 1.5, 2.25, 1.0, 3.5, -1.5, 4.0, 3.0, 2.0, 16.0
    .float 0.1, 0.2, 1.1, 10.0

    .text
main:
    la     t0, vals
    flw    ft0, 0(t0)       # 1.5
    flw    ft1, 4(t0)       # 2.25
    fadd.s fs0, ft0, ft1    # 3.75
    flw    ft2, 8(t0)       # 1.0
    flw    ft3, 12(t0)      # 3.5
    fsub.s fs1, ft2, ft3    # -2.5
    flw    ft4, 16(t0)      # -1.5
    flw    ft5, 20(t0)      # 4.0
    fmul.s fs2, ft4, ft5    # -6.0
    flw    ft6, 24(t0)      # 3.0
    fdiv.s fs3, ft2, ft6    # 1/3
    flw    ft7, 28(t0)      # 2.0
    fsqrt.s fs4, ft7        # sqrt(2)
    flw    ft8, 32(t0)      # 16.0
    fsqrt.s fs5, ft8        # exactly 4.0
    li     t1, 0x80000000
    fmv.w.x ft9, t1         # -0.0
    fsqrt.s fs6, ft9        # sqrt(-0) = -0 (not NaN)
    flw    ft10, 36(t0)     # 0.1
    flw    ft11, 40(t0)     # 0.2
    fadd.s fs7, ft10, ft11  # not exactly 0.3
    flw    ft0, 44(t0)      # 1.1
    fmul.s fs8, ft0, ft0
    flw    ft1, 48(t0)      # 10.0
    fdiv.s fs9, ft1, ft5    # 10 / 4 = 2.5 exactly
    fsub.s fs10, ft2, ft2   # x - x = +0
    fadd.s fs11, ft6, ft5   # 3 + 4 = 7 exactly

    li     a7, 10
    ecall
