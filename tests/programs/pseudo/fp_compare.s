# FP pseudo-instructions from the RARS table:
#   fgt.s rd, fs, ft = flt.s rd, ft, fs     fge.s rd, fs, ft = fle.s rd, ft, fs
#   frsr rd = frcsr rd                      fssr [rd,] rs = fscsr [rd,] rs
# Being flt.s/fle.s, both are signalling comparisons: a NaN operand gives 0
# and raises NV (0x10). -0.0 and +0.0 compare equal.
#
#   fgt.s: 2 > 1, 1 > 2, 2 > 2, +0 > -0, nan > 2  -> 1 0 0 0 0
#   fge.s: 2 >= 2, 1 >= 2, 2 >= 1, +0 >= -0, 2 >= nan -> 1 0 1 1 0
#   fssr 0x45 / frsr -> 0x45; fssr s10, 0x21 swaps: s10 = 0x45; frsr -> 0x21
#
# @expect s0=1 s1=0 s2=0 s3=0 s4=0 a0=0 a1=0x10
# @expect s5=1 s6=0 s7=1 s8=1 s9=0 a2=0x10
# @expect a3=0x45 s10=0x45 a4=0x21 s11=0x21
# @expect-fflags 0x01
# @rars yes

    .data
vals:
    .float 2.0, 1.0, -0.0
nan:
    .word 0x7fc00000

    .text
main:
    la    t0, vals
    flw   ft0, 0(t0)        # 2.0
    flw   ft1, 4(t0)        # 1.0
    flw   ft2, 8(t0)        # -0.0
    fmv.w.x ft3, zero       # +0.0
    la    t0, nan
    flw   ft4, 0(t0)

    fgt.s s0, ft0, ft1
    fgt.s s1, ft1, ft0
    fgt.s s2, ft0, ft0
    fgt.s s3, ft3, ft2
    frflags a0              # no flag yet
    fgt.s s4, ft4, ft0
    frflags a1              # NV

    fsflags zero
    fge.s s5, ft0, ft0
    fge.s s6, ft1, ft0
    fge.s s7, ft0, ft1
    fge.s s8, ft3, ft2
    fge.s s9, ft0, ft4
    frflags a2              # NV

    li    t1, 0x45
    fssr  t1                # frm = 2, fflags = 0x05
    frsr  a3
    li    t2, 0x21
    fssr  s10, t2           # swap: s10 = old fcsr
    frsr  s11
    frcsr a4                # the same CSR

    li    a7, 10
    ecall
