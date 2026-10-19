# fcvt.w.s / fcvt.wu.s with round-to-nearest-even on exact ties whose even
# neighbour is BELOW: x.5 with x even must round down to x, e.g. 2.5 -> 2,
# -2.5 -> -2, 4.5 -> 4, 1048576.5 -> 1048576 (the spec's "ties to even").
# The same values under rmm round away from zero.
#
# RARS 1.6 rounds these particular ties away from zero (2.5 -> 3, while
# 0.5 -> 0 and 1.5 -> 2 are right), so this file is @rars no and the
# expectations come from the RISC-V spec instead.
#
# @expect s0=2 s1=-2 s2=4 s3=-4 s4=1048576 s5=2 s6=0
# @expect s7=3 s8=-3 s9=1048577 s10=2 s11=4
# @expect-fflags 0x01
# @rars no

    .data
vals:
    .float 2.5, -2.5, 4.5, -4.5, 1048576.5, 0.5

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)
    fcvt.w.s s0, ft0, rne   # 2.5 -> 2
    flw  ft1, 4(t0)
    fcvt.w.s s1, ft1, rne   # -2.5 -> -2
    flw  ft2, 8(t0)
    fcvt.w.s s2, ft2, rne   # 4.5 -> 4
    flw  ft3, 12(t0)
    fcvt.w.s s3, ft3, rne   # -4.5 -> -4
    flw  ft4, 16(t0)
    fcvt.w.s s4, ft4, rne   # 1048576.5 -> 1048576
    fcvt.wu.s s5, ft0, rne  # unsigned 2.5 -> 2
    flw  ft5, 20(t0)
    fcvt.w.s s6, ft5        # dynamic mode, frm = rne: 0.5 -> 0
    fcvt.w.s s7, ft0, rmm   # rmm: 2.5 -> 3
    fcvt.w.s s8, ft1, rmm   # -2.5 -> -3
    fcvt.w.s s9, ft4, rmm   # 1048576.5 -> 1048577
    fcvt.w.s s10, ft0       # dynamic rne again: 2
    fcvt.wu.s s11, ft2      # dynamic rne: 4.5 -> 4

    li   a7, 10
    ecall
