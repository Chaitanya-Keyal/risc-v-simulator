# Fused multiply-add: one rounding for the whole a*b+c.
#   fmadd.s  =  (a*b) + c        fmsub.s  =  (a*b) - c
#   fnmsub.s = -(a*b) + c        fnmadd.s = -(a*b) - c
# With a = b = 1 + 2^-12 and c = -(1 + 2^-11), a*b = 1 + 2^-11 + 2^-24
# exactly, so the fused result is 2^-24 (exact). Doing fmul then fadd
# rounds the product first (a tie, kept even at 1 + 2^-11) and gives 0.
# (The invalid flag for inf * 0 + qNaN and the sign of exact zero results
# under rdn are in fused_special.s: RARS 1.6 gets both wrong.)
#
# @expect-freg fs0=7.0 fs1=5.0 fs2=-5.0 fs3=-7.0
# @expect-freg fs4=0x33800000 fs5=0.0 fs6=nan fs7=0x3f800001 fs8=1.0
# @expect-freg fs9=0.0 fs11=0.0
# @expect s0=0 s1=1 s2=0
# @expect-fflags 0x01
# @rars yes

    .data
vals:
    .float 2.0, 3.0, 1.0, -1.0
    .word  0x3f800800       # 16: 1 + 2^-12
    .word  0xbf801000       # 20: -(1 + 2^-11)
    .word  0x7f800000       # 24: +inf
    .word  0x7fc00000       # 28: quiet NaN
    .word  0x33800000       # 32: 2^-24
    .float 1.5, -2.25       # 36, 40

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 2.0
    flw  ft1, 4(t0)         # 3.0
    flw  ft2, 8(t0)         # 1.0
    flw  ft3, 12(t0)        # -1.0
    fmadd.s  fs0, ft0, ft1, ft2     # 2*3 + 1
    fmsub.s  fs1, ft0, ft1, ft2     # 2*3 - 1
    fnmsub.s fs2, ft0, ft1, ft2     # -(2*3) + 1
    fnmadd.s fs3, ft0, ft1, ft2     # -(2*3) - 1

    flw  ft4, 16(t0)
    flw  ft5, 20(t0)
    fmadd.s fs4, ft4, ft4, ft5      # fused: 2^-24, exact
    frflags s0                      # no flag: it was exact
    fmul.s  ft6, ft4, ft4           # separate multiply rounds (inexact)...
    fadd.s  fs5, ft6, ft5           # ... and the 2^-24 is lost
    frflags s1
    fsflags zero

    flw  ft7, 24(t0)                # inf
    flw  ft8, 28(t0)                # qNaN
    fmadd.s fs6, ft7, ft2, ft8      # inf * 1 + qNaN = NaN (quiet: no flag)
    frflags s2

    flw  ft10, 32(t0)               # 2^-24
    fmadd.s fs7, ft2, ft2, ft10, rup  # 1*1 + 2^-24 rounds up
    fmadd.s fs8, ft2, ft2, ft10       # rne: tie stays at 1.0
    fmadd.s fs9, ft2, ft3, ft2        # 1*-1 + 1 = +0
    flw  ft11, 36(t0)               # 1.5
    flw  ft6, 40(t0)                # -2.25
    fmadd.s fs11, ft11, ft11, ft6   # 1.5^2 - 2.25 = 0 exactly

    li   a7, 10
    ecall
