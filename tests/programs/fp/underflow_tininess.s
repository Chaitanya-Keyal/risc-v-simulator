# Underflow tininess is detected AFTER rounding in RISC-V (the convention
# of Berkeley SoftFloat's RISC-V model): a result is tiny only if rounding
# it to 24 bits with an unbounded exponent still gives something below
# FLT_MIN = 2^-126.
#
#   0x3f800001 * 0x007fffff = (1 + 2^-23)(2^-126 - 2^-149)
#                           = 2^-126 - 2^-172 exactly
# This is below FLT_MIN, but it rounds up to FLT_MIN itself, so it is NOT
# tiny after rounding: the result is FLT_MIN (0x00800000) with only the
# inexact flag (0x01), no underflow. A product that stays below FLT_MIN
# after rounding (FLT_MIN * 0.75) does raise UF + NX (0x03).
#
# RARS 1.6 detects tininess before rounding and reports 0x03 for the first
# product, so this file is @rars no.
#
# @expect-freg fs0=0x00800000 fs1=0x00600000
# @expect s0=0x01 s1=0x00
# @expect-fflags 0x00
# @rars no

    .data
vals:
    .word 0x3f800001        # 1 + 2^-23
    .word 0x007fffff        # the largest subnormal, 2^-126 - 2^-149
    .word 0x00800000        # FLT_MIN
    .float 0.75

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)
    flw  ft1, 4(t0)
    flw  ft2, 8(t0)
    flw  ft3, 12(t0)
    fmul.s fs0, ft0, ft1    # rounds up to exactly FLT_MIN
    frflags s0              # NX only
    fsflags zero
    fmul.s fs1, ft2, ft3    # 0.75 * 2^-126 = 3 * 2^-128: exact subnormal
    frflags s1              # exact, so no flags at all
    fsflags zero

    li   a7, 10
    ecall
