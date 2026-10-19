# Floating-point comparisons write 0 or 1 to an integer register.
#
# Part 1 (ordinary values): each result is shifted into s0, first in the
# highest bit:
#   feq 1,1  feq 1,2  flt 1,2  flt 2,1  fle 2,2  flt 2,2
#   feq -0,+0  flt -0,+0  fle +0,-0  flt -max,1  feq max,max  fle max,2
#   expected bits: 1 0 1 0 1 0 1 0 1 1 1 0
# (Comparisons against infinities are in compare_inf.s: RARS 1.6 gets
# flt/fle with infinite operands wrong.)
#
# Part 2 (NaN operands): every comparison with a NaN is false. feq is a
# quiet comparison (invalid only for a signaling NaN); flt and fle signal
# invalid for any NaN. s1 collects the results; s2-s6 hold the flags
# raised by each comparison.
#
# @expect s0=0xaae s1=0 s2=0 s3=0x10 s4=0x10 s5=0x10 s6=0
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .word 0x3f800000        # 0: 1.0
    .word 0x40000000        # 4: 2.0
    .word 0x00000000        # 8: +0.0
    .word 0x80000000        # 12: -0.0
    .word 0xff7fffff        # 16: -FLT_MAX
    .word 0x7f7fffff        # 20: FLT_MAX
    .word 0x7fc00000        # 24: quiet NaN
    .word 0x7f800001        # 28: signaling NaN

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.0
    flw  ft1, 4(t0)         # 2.0
    flw  ft2, 8(t0)         # +0
    flw  ft3, 12(t0)        # -0
    flw  ft4, 16(t0)        # -FLT_MAX
    flw  ft5, 20(t0)        # FLT_MAX
    flw  ft8, 24(t0)        # qNaN
    flw  ft9, 28(t0)        # sNaN

    li   s0, 0
    feq.s  t1, ft0, ft0
    slli s0, s0, 1
    or   s0, s0, t1
    feq.s  t1, ft0, ft1
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft0, ft1
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft1, ft0
    slli s0, s0, 1
    or   s0, s0, t1
    fle.s  t1, ft1, ft1
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft1, ft1
    slli s0, s0, 1
    or   s0, s0, t1
    feq.s  t1, ft3, ft2
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft3, ft2
    slli s0, s0, 1
    or   s0, s0, t1
    fle.s  t1, ft2, ft3
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft4, ft0
    slli s0, s0, 1
    or   s0, s0, t1
    feq.s  t1, ft5, ft5
    slli s0, s0, 1
    or   s0, s0, t1
    fle.s  t1, ft5, ft1
    slli s0, s0, 1
    or   s0, s0, t1

    li   s1, 0
    feq.s t1, ft8, ft8      # quiet NaN, quiet compare: no flag
    or   s1, s1, t1
    frflags s2
    fsflags zero
    feq.s t1, ft9, ft0      # signaling NaN: invalid
    or   s1, s1, t1
    frflags s3
    fsflags zero
    flt.s t1, ft8, ft0      # flt signals on a quiet NaN
    or   s1, s1, t1
    frflags s4
    fsflags zero
    fle.s t1, ft0, ft8      # so does fle
    or   s1, s1, t1
    frflags s5
    fsflags zero
    feq.s t1, ft8, ft0
    or   s1, s1, t1
    frflags s6

    li   a7, 10
    ecall
