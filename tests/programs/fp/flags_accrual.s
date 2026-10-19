# fflags are sticky: each operation ORs its exception flags in, and they
# stay set until software clears them. Bits: NX 0x01 inexact, UF 0x02
# underflow, OF 0x04 overflow, DZ 0x08 divide by zero, NV 0x10 invalid.
#   1/3             -> NX            fflags 0x01
#   1/0             -> DZ            fflags 0x09
#   0/0             -> NV            fflags 0x19
#   FLT_MAX * 2     -> OF + NX       fflags 0x1d
#   1e-30 * 1e-30   -> UF + NX       fflags 0x1f
#   exact 1 + 1     -> nothing new   fflags 0x1f
# Then fsflags writes the flags (returning the old value in its two-operand
# form), and csrrci / csrrsi clear and set individual bits.
#
# @expect s0=0x01 s1=0x09 s2=0x19 s3=0x1d s4=0x1f s5=0x1f
# @expect s6=0x1f s7=0x03 s8=0x02 s9=0x0a
# @expect-fflags 0x0a
# @rars yes

    .data
vals:
    .float 1.0, 3.0, 0.0, 2.0, 1e-30
fmax:
    .word  0x7f7fffff

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.0
    flw  ft1, 4(t0)         # 3.0
    flw  ft2, 8(t0)         # 0.0
    flw  ft3, 12(t0)        # 2.0
    flw  ft4, 16(t0)        # 1e-30
    flw  ft5, 20(t0)        # FLT_MAX

    fdiv.s ft6, ft0, ft1
    frflags s0
    fdiv.s ft6, ft0, ft2
    frflags s1
    fdiv.s ft6, ft2, ft2
    frflags s2
    fmul.s ft6, ft5, ft3
    frflags s3
    fmul.s ft6, ft4, ft4
    frflags s4
    fadd.s ft6, ft0, ft0
    frflags s5

    li   t1, 0x03
    fsflags s6, t1          # swap: s6 = old flags (0x1f), flags = 0x03
    frflags s7
    csrrci zero, fflags, 1  # clear NX
    frflags s8
    csrrsi zero, fflags, 8  # set DZ
    frflags s9

    li   a7, 10
    ecall
