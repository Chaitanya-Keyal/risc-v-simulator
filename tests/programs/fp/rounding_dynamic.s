# Dynamic rounding: instructions assembled without an rm operand use
# rm = dyn, which takes the mode from the frm CSR (fcsr bits 7:5). fsrm
# writes frm, frrm reads it, and the two-operand fsrm swaps (returns the
# old value). A static rm operand still overrides frm.
#
#   frm   fcvt.w.s(1.5)   1.0 + 2^-24
#   rne   2               1.0
#   rtz   1               1.0
#   rdn   1               1.0
#   rup   2               0x3f800001
#   rmm   2               0x3f800001
#
# @expect a0=2 a1=1 a2=1 a3=2 a4=2 a5=-2 a6=2 s0=4 s1=4 s2=0x41 s3=0
# @expect-freg fs0=1.0 fs1=1.0 fs2=1.0 fs3=0x3f800001 fs4=0x3f800001
# @expect-fflags 0x01
# @rars yes

    .data
vals:
    .float 1.5, 1.0, -1.5
tiny:
    .word  0x33800000       # 2^-24

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.5
    flw  ft1, 4(t0)         # 1.0
    flw  ft2, 8(t0)         # -1.5
    flw  ft3, 12(t0)        # 2^-24

    li   t1, 0              # rne
    fsrm t1
    fcvt.w.s a0, ft0
    fadd.s fs0, ft1, ft3
    li   t1, 1              # rtz
    fsrm t1
    fcvt.w.s a1, ft0
    fadd.s fs1, ft1, ft3
    li   t1, 2              # rdn
    fsrm t1
    fcvt.w.s a2, ft0
    fadd.s fs2, ft1, ft3
    li   t1, 3              # rup
    fsrm t1
    fcvt.w.s a3, ft0
    fadd.s fs3, ft1, ft3
    li   t1, 4              # rmm
    fsrm t1
    fcvt.w.s a4, ft0
    fadd.s fs4, ft1, ft3

    frrm s0                 # 4
    li   t1, 2
    fsrm s1, t1             # swap: s1 = old frm (4), frm = rdn
    frcsr s2                # frm in bits 7:5, inexact flag in bit 0: 0x41
    fcvt.w.s a5, ft2        # rdn: -1.5 -> -2
    fcvt.w.s a6, ft0, rup   # static rup beats frm = rdn: 2
    fsrm zero               # back to rne
    frrm s3

    li   a7, 10
    ecall
