# Fused multiply-add special cases from the RISC-V spec / IEEE-754:
#   - inf * 0 + qNaN must raise invalid (0x10) even though the addend is a
#     quiet NaN; the result is the canonical NaN.
#   - an exact zero from adding a product and an addend of opposite signs
#     is +0 in every rounding mode except rdn, where it is -0 (the same
#     rule as for fadd/fsub). This also holds when both are zero:
#     (+0 * +0) + (-0) is +0, or -0 under rdn.
#
# RARS 1.6 raises no flag for the first case and returns +0 under rdn, so
# this file is @rars no and the expectations follow the spec.
#
# @expect-freg fs0=nan fs1=0.0 fs2=-0.0 fs3=-0.0 fs4=0.0 fs5=-0.0 fs6=-0.0
# @expect s0=0x10
# @expect-fflags 0x00
# @rars no

    .data
vals:
    .float 1.0, -1.0
    .word  0x7f800000       # 8: +inf
    .word  0x7fc00000       # 12: quiet NaN
    .word  0x80000000       # 16: -0.0

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.0
    flw  ft1, 4(t0)         # -1.0
    flw  ft2, 8(t0)         # inf
    flw  ft3, 12(t0)        # qNaN
    flw  ft4, 16(t0)        # -0.0
    fmv.w.x ft5, zero       # +0.0

    fmadd.s fs0, ft2, ft5, ft3      # inf * 0 + qNaN: invalid
    frflags s0
    fsflags zero

    fmadd.s fs1, ft0, ft1, ft0      # 1*-1 + 1 = +0 (rne)
    fmadd.s fs2, ft0, ft1, ft0, rdn # ... -0 when rounding down
    fnmsub.s fs3, ft0, ft0, ft0, rdn # -(1*1) + 1 = -0 under rdn
    fmadd.s fs4, ft5, ft5, ft4      # (+0 * +0) + (-0) = +0
    fmadd.s fs5, ft5, ft5, ft4, rdn # ... -0 under rdn
    fmsub.s fs6, ft5, ft5, ft5, rdn # (+0 * +0) - (+0) = -0 under rdn

    li   a7, 10
    ecall
