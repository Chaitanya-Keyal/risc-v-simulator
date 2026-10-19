# fmin.s / fmax.s (RISC-V F v2.2 semantics):
#   - -0.0 is treated as smaller than +0.0
#   - if one input is NaN the result is the other input
#   - if both inputs are NaN the result is the canonical NaN 0x7fc00000
#   - a signaling NaN input raises invalid (0x10) even when the result is
#     not NaN; quiet NaNs raise nothing
# The flags after each NaN case are captured with frflags and cleared.
#
# @expect-freg fs0=1.0 fs1=2.0 fs2=-0.0 fs3=-0.0 fs4=0.0 fs5=0.0
# @expect-freg fs6=3.0 fs7=3.0 fs8=nan fs9=1.0 fs10=nan fs11=1.0
# @expect s0=0 s1=0 s2=0x10 s3=0x10 s4=0
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .word 0x3f800000        # 0: 1.0
    .word 0x40000000        # 4: 2.0
    .word 0x00000000        # 8: +0.0
    .word 0x80000000        # 12: -0.0
    .word 0x7fc12345        # 16: quiet NaN with a payload
    .word 0x40400000        # 20: 3.0
    .word 0xffc00000        # 24: negative quiet NaN
    .word 0x7f800001        # 28: signaling NaN
    .word 0x7f800000        # 32: +inf

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.0
    flw  ft1, 4(t0)         # 2.0
    flw  ft2, 8(t0)         # +0
    flw  ft3, 12(t0)        # -0
    flw  ft4, 16(t0)        # qNaN
    flw  ft5, 20(t0)        # 3.0
    flw  ft6, 24(t0)        # -qNaN
    flw  ft7, 28(t0)        # sNaN
    flw  ft8, 32(t0)        # +inf

    fmin.s fs0, ft0, ft1
    fmax.s fs1, ft0, ft1
    fmin.s fs2, ft2, ft3    # -0 < +0
    fmin.s fs3, ft3, ft2
    fmax.s fs4, ft3, ft2
    fmax.s fs5, ft2, ft3
    fmin.s fs6, ft4, ft5    # NaN loses: 3.0
    fmax.s fs7, ft5, ft4
    frflags s0              # quiet NaNs: no flag
    fmin.s fs8, ft4, ft6    # both NaN: canonical NaN, payload dropped
    frflags s1
    fmin.s fs9, ft7, ft0    # sNaN loses too, but raises invalid
    frflags s2
    fsflags zero
    fmax.s fs10, ft7, ft7   # both NaN
    frflags s3
    fsflags zero
    fmin.s fs11, ft8, ft0   # min(inf, 1) = 1
    frflags s4

    li   a7, 10
    ecall
