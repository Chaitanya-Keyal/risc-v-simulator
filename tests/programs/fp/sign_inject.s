# Sign injection: fsgnj.s takes the magnitude of rs1 and the sign of rs2,
# fsgnjn.s the inverted sign of rs2, fsgnjx.s the xor of both signs. The
# pseudo-instructions fmv.s, fneg.s and fabs.s are built from them. These
# are pure bit operations: NaN payloads (even signaling ones) pass through
# unchanged and no exception flags are raised.
#
# @expect-freg fs0=-1.5 fs1=1.5 fs2=1.5 fs3=-1.5 fs4=1.5 fs5=-1.5
# @expect-freg fs6=1.5 fs7=-1.5 fs8=-1.5 fs9=-0.0 fs10=0.0
# @expect s0=0xffc12345 s1=0x7fc12345 s2=0xff800001 s3=0x7f800001
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .word 0x3fc00000        # 0: 1.5
    .word 0xc0000000        # 4: -2.0
    .word 0xbfc00000        # 8: -1.5
    .word 0x7fc12345        # 12: quiet NaN with a payload
    .word 0x7f800001        # 16: signaling NaN
    .word 0x80000000        # 20: -0.0

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.5
    flw  ft1, 4(t0)         # -2.0
    flw  ft2, 8(t0)         # -1.5
    flw  ft3, 12(t0)        # qNaN
    flw  ft4, 16(t0)        # sNaN
    flw  ft5, 20(t0)        # -0.0

    fsgnj.s  fs0, ft0, ft1  # |1.5| with the sign of -2: -1.5
    fsgnj.s  fs1, ft2, ft0  # |-1.5| with the sign of 1.5: 1.5
    fsgnjn.s fs2, ft0, ft1  # inverted negative sign: positive
    fsgnjn.s fs3, ft0, ft0  # inverted own sign: negation
    fsgnjx.s fs4, ft2, ft1  # negative xor negative: positive
    fsgnjx.s fs5, ft0, ft1  # positive xor negative: negative
    fabs.s   fs6, ft2
    fneg.s   fs7, ft0
    fmv.s    fs8, ft2
    fmv.w.x  ft10, zero     # +0.0
    fneg.s   fs9, ft10      # -(+0) = -0
    fabs.s   fs10, ft5      # |-0| = +0

    fneg.s   ft6, ft3       # NaN bits pass through untouched
    fmv.x.w  s0, ft6
    fabs.s   ft7, ft6
    fmv.x.w  s1, ft7
    fsgnj.s  ft8, ft4, ft1  # signaling NaN keeps its payload, gains a sign
    fmv.x.w  s2, ft8
    fabs.s   ft9, ft8
    fmv.x.w  s3, ft9

    li   a7, 10
    ecall
