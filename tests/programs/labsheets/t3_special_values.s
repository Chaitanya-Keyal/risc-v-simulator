# Lab sheet 5, Appendix: the special-value reference. One case per block,
# each flag isolated: the operation, frflags into its own x register, then
# fsflags zero so the next case starts clean. Reconstructed from the sheet's
# Appendix table and Section 9 figures.
# The sheet's figures: 72 instructions; with the forwarding unit 76 cycles
# (72 + 4) and no stall, since every operand is loaded, or made by fneg.s,
# at least two instructions before its first use; single-cycle 72.
# The sheet also gives figures for the stall unit and a forwards count:
#   85 cycles, 9 stalls; 7 forwards.
# Those fit an earlier design, in which the stall unit also waited for a
# producer in WB and ecall did not read a7 and a0 through the hazard unit.
# The final reference does neither (its lab 5 sample tests in
# tests/reference/lab5_fp and the evaluator's sample.txt show it), so they
# are not checked here.
#
# Flags: NV 0x10, DZ 0x08, OF 0x04, UF 0x02, NX 0x01.
#
# @expect s0=0x10 s1=0x08 s2=0x05 s3=0x03 s4=0 s5=0x10 s6=0 s7=0x10
# @expect s8=0x10 s9=0x10 s10=0 s11=0x10 a0=0 a1=0 a2=0 a3=0 a4=0x10
# @expect a5=0x10 a6=0
# @expect t1=0 t2=0 t3=0 t4=0x100 a7=10
# @expect-freg ft0=0x00000000 ft1=0x3f800000 ft2=0x7f7fffff ft3=0x00800000
# @expect-freg ft4=0x00000001 ft5=0x7f800000 ft6=0x7fc00000 ft7=0x7fa00000
# @expect-freg ft8=0x80000000 ft9=0xbf800000
# @expect-freg fs0=0x7fc00000 fs1=0x7f800000 fs2=0x7f800000 fs3=0x00000000
# @expect-freg fs4=0x00000001 fs5=0x7fc00000 fs6=0x7fc00000 fs7=0x7fc00000
# @expect-freg fs8=0x7fc00000 fs9=0x7fc00000 fs10=0x3f800000 fs11=0x3f800000
# @expect-freg fa0=0x7fc00000 fa1=0x80000000 fa2=0x00000000 fa3=0xffa00000
# @expect-fflags 0x00
# @expect-counters single-cycle cycles=72
# @expect-counters forward/2bit cycles=76 stalls=0 retired=72
# RARS 1.6 returns a signalling NaN unchanged from arithmetic without NV
# (sNaN + 1.0) and raises no NV for fmadd.s(inf, 0, qNaN).
# @rars no

    .data
consts:
    .word  0x7f7fffff       # 0:  FLT_MAX
    .word  0x00800000       # 4:  FLT_MIN (smallest normal)
    .word  0x00000001       # 8:  min_subnormal
    .word  0x7f800000       # 12: +inf
    .word  0x7fc00000       # 16: quiet NaN
    .word  0x7fa00000       # 20: signalling NaN
    .float 0.0, 1.0         # 24, 28

    .text
main:
    la     t0, consts
    flw    ft2, 0(t0)       # FLT_MAX
    flw    ft3, 4(t0)       # FLT_MIN
    flw    ft4, 8(t0)       # min_subnormal
    flw    ft5, 12(t0)      # +inf
    flw    ft6, 16(t0)      # qNaN
    flw    ft7, 20(t0)      # sNaN
    flw    ft0, 24(t0)      # +0.0
    flw    ft1, 28(t0)      # 1.0
    fneg.s ft8, ft0         # -0.0 (a bit operation: no flags)
    fneg.s ft9, ft1         # -1.0

    # 0.0 / 0.0 -> canonical NaN, NV
    fdiv.s fs0, ft0, ft0
    frflags s0
    fsflags zero

    # 1.0 / 0.0 -> +inf, DZ
    fdiv.s fs1, ft1, ft0
    frflags s1
    fsflags zero

    # FLT_MAX + FLT_MAX -> +inf, OF and NX
    fadd.s fs2, ft2, ft2
    frflags s2
    fsflags zero

    # FLT_MIN * FLT_MIN -> +0, UF and NX
    fmul.s fs3, ft3, ft3
    frflags s3
    fsflags zero

    # min_subnormal * 1.0 -> min_subnormal, no flag (subnormal but exact)
    fmul.s fs4, ft4, ft1
    frflags s4
    fsflags zero

    # inf - inf -> canonical NaN, NV
    fsub.s fs5, ft5, ft5
    frflags s5
    fsflags zero

    # qNaN + 1.0 -> canonical NaN, no flag (a quiet NaN propagates quietly)
    fadd.s fs6, ft6, ft1
    frflags s6
    fsflags zero

    # sNaN + 1.0 -> canonical NaN, NV
    fadd.s fs7, ft7, ft1
    frflags s7
    fsflags zero

    # sqrt(-1.0) -> canonical NaN, NV
    fsqrt.s fs8, ft9
    frflags s8
    fsflags zero

    # fmadd.s(inf, 0.0, qNaN) -> canonical NaN, NV (RISC-V rule: inf * 0 is
    # invalid whatever the addend)
    fmadd.s fs9, ft5, ft0, ft6
    frflags s9
    fsflags zero

    # fmin.s(qNaN, 1.0) -> 1.0, no flag (a NaN never wins)
    fmin.s fs10, ft6, ft1
    frflags s10
    fsflags zero

    # fmin.s(sNaN, 1.0) -> 1.0, NV
    fmin.s fs11, ft7, ft1
    frflags s11
    fsflags zero

    # fmin.s(qNaN, qNaN) -> canonical NaN, no flag
    fmin.s fa0, ft6, ft6
    frflags a0
    fsflags zero

    # fmin.s(-0.0, +0.0) -> -0.0, no flag
    fmin.s fa1, ft8, ft0
    frflags a1
    fsflags zero

    # fmax.s(-0.0, +0.0) -> +0.0, no flag
    fmax.s fa2, ft8, ft0
    frflags a2
    fsflags zero

    # feq.s(qNaN, qNaN) -> 0, no flag (the quiet compare)
    feq.s  t1, ft6, ft6
    frflags a3
    fsflags zero

    # flt.s(qNaN, 1.0) -> 0, NV (signalling compare: any NaN)
    flt.s  t2, ft6, ft1
    frflags a4
    fsflags zero

    # feq.s(sNaN, 1.0) -> 0, NV (quiet compare, but the NaN is signalling)
    feq.s  t3, ft7, ft1
    frflags a5
    fsflags zero

    # fneg.s(sNaN) -> 0xffa00000, no flag (bits only: the payload survives)
    fneg.s fa3, ft7
    frflags a6
    fsflags zero

    fclass.s t4, fa3        # still a signalling NaN: bit 8 (0x100)

    addi a7, zero, 10
    ecall
