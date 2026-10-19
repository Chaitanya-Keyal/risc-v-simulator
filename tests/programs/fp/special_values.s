# Operations that produce infinities and NaNs, and the exception flag each
# one raises (read with frflags, then cleared with fsflags zero):
#   FLT_MAX * 2   -> +inf, overflow + inexact (0x05)
#   1 / 0         -> +inf, divide by zero      (0x08)
#   0 / 0         -> NaN,  invalid             (0x10)
#   sqrt(-1)      -> NaN,  invalid             (0x10)
#   inf - inf     -> NaN,  invalid             (0x10)
#   inf * 0       -> NaN,  invalid             (0x10)
#   1e-30 ^ 2     -> +0,   underflow + inexact (0x03)
#   -1 / 0        -> -inf, divide by zero      (0x08)
#   1 / inf       -> +0,   exact               (0x00)
# Every NaN produced by arithmetic is the canonical NaN 0x7fc00000.
#
# @expect-freg fs0=inf fs1=inf fs2=nan fs3=nan fs4=nan fs5=nan fs6=0.0
# @expect-freg fs7=-inf fs8=0.0
# @expect s0=0x05 s1=0x08 s2=0x10 s3=0x10 s4=0x10 s5=0x10 s6=0x03 s7=0x08 s8=0
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .word  0x7f7fffff       # FLT_MAX (the largest finite float)
    .float 2.0, 1.0, 0.0, -1.0, 1e-30

    .text
main:
    la     t0, vals
    flw    ft0, 0(t0)       # FLT_MAX
    flw    ft1, 4(t0)       # 2.0
    flw    ft2, 8(t0)       # 1.0
    flw    ft3, 12(t0)      # 0.0
    flw    ft4, 16(t0)      # -1.0
    flw    ft5, 20(t0)      # 1e-30

    fmul.s fs0, ft0, ft1
    frflags s0
    fsflags zero
    fdiv.s fs1, ft2, ft3
    frflags s1
    fsflags zero
    fdiv.s fs2, ft3, ft3
    frflags s2
    fsflags zero
    fsqrt.s fs3, ft4
    frflags s3
    fsflags zero
    fsub.s fs4, fs1, fs1    # inf - inf
    frflags s4
    fsflags zero
    fmul.s fs5, fs1, ft3    # inf * 0
    frflags s5
    fsflags zero
    fmul.s fs6, ft5, ft5    # far below the smallest subnormal
    frflags s6
    fsflags zero
    fdiv.s fs7, ft4, ft3    # -1 / 0
    frflags s7
    fsflags zero
    fdiv.s fs8, ft2, fs1    # 1 / inf
    frflags s8

    li     a7, 10
    ecall
