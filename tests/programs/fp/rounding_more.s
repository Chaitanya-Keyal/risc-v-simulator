# More static rounding: inexact quotients and roots, overflow and the sign
# of an exact zero all depend on the rounding mode.
#   1/3:   rne/rup/rmm round up to 0x3eaaaaab, rtz/rdn give 0x3eaaaaaa
#  -1/3:   rdn/rne/rmm give 0xbeaaaaab, rtz/rup give 0xbeaaaaaa
#   sqrt(2) with rup rounds up to 0x3fb504f4 (rne gives 0x3fb504f3)
#   FLT_MAX * 2 overflows to inf (rne, rup, rmm) or to FLT_MAX (rtz, rdn)
#  -FLT_MAX * 2 overflows to -inf (rne, rdn, rmm) or to -FLT_MAX (rtz, rup)
#   1 - 1 is +0, except -0 when rounding down
#
# @expect-freg fs0=0x3eaaaaab fs1=0x3eaaaaaa fs2=0x3eaaaaaa fs3=0x3eaaaaab fs4=0x3eaaaaab
# @expect-freg fs5=0xbeaaaaab fs6=0xbeaaaaaa fs7=0xbeaaaaab fs8=0xbeaaaaaa fs9=0xbeaaaaab
# @expect-freg fs10=0x3fb504f4 fs11=0x3fb504f3
# @expect-freg fa0=inf fa1=0x7f7fffff fa2=0x7f7fffff fa3=inf fa4=inf
# @expect-freg fa5=-inf fa6=0xff7fffff fa7=-inf ft8=0xff7fffff ft9=-inf
# @expect-freg ft10=-0.0 ft11=0.0
# @expect-fflags 0x05
# @rars yes

    .data
vals:
    .float 1.0, 3.0, -1.0, 2.0
fmax:
    .word  0x7f7fffff       # FLT_MAX

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.0
    flw  ft1, 4(t0)         # 3.0
    flw  ft2, 8(t0)         # -1.0
    flw  ft3, 12(t0)        # 2.0
    flw  ft4, 16(t0)        # FLT_MAX
    fneg.s ft5, ft4         # -FLT_MAX

    fdiv.s fs0, ft0, ft1, rne
    fdiv.s fs1, ft0, ft1, rtz
    fdiv.s fs2, ft0, ft1, rdn
    fdiv.s fs3, ft0, ft1, rup
    fdiv.s fs4, ft0, ft1, rmm
    fdiv.s fs5, ft2, ft1, rne
    fdiv.s fs6, ft2, ft1, rtz
    fdiv.s fs7, ft2, ft1, rdn
    fdiv.s fs8, ft2, ft1, rup
    fdiv.s fs9, ft2, ft1, rmm
    fsqrt.s fs10, ft3, rup
    fsqrt.s fs11, ft3, rtz

    fmul.s fa0, ft4, ft3, rne
    fmul.s fa1, ft4, ft3, rtz
    fmul.s fa2, ft4, ft3, rdn
    fmul.s fa3, ft4, ft3, rup
    fmul.s fa4, ft4, ft3, rmm
    fmul.s fa5, ft5, ft3, rne
    fmul.s fa6, ft5, ft3, rtz
    fmul.s fa7, ft5, ft3, rdn
    fmul.s ft8, ft5, ft3, rup
    fmul.s ft9, ft5, ft3, rmm

    fsub.s ft10, ft0, ft0, rdn  # exact zero rounds to -0 only in rdn
    fsub.s ft11, ft0, ft0, rup

    li   a7, 10
    ecall
