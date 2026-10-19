# Static rounding modes: the rm operand of an instruction overrides frm.
#
# Part 1: fcvt.w.s of six values under rne rtz rdn rup rmm. The five
# integer results of one value are packed as nibbles (result + 8), rne in
# the highest nibble, so 0xa99aa means 2 1 1 2 2.
#   1.5 -> 2 1 1 2 2     -1.5 -> -2 -1 -2 -1 -2     3.5 -> 4 3 3 4 4
#  -0.5 -> 0 0 -1 0 -1    2.7 -> 3 2 2 3 3          -2.7 -> -3 -2 -3 -2 -3
# (Ties like 2.5 that rne rounds down to an even integer are in
# fcvt_ties_even.s: RARS 1.6 gets those wrong.)
#
# Part 2: fadd.s of an exact tie, 1 + 2^-24 (half an ulp of 1.0), and of
# -1 - 2^-24. Ties to even keeps 1.0, rmm rounds the tie away from zero,
# and the directed modes depend on the sign:
#   1 + 2^-24  -> rne 1.0, rtz 1.0, rdn 1.0,          rup 0x3f800001, rmm 0x3f800001
#  -1 - 2^-24  -> rne -1,  rtz -1,  rdn 0xbf800001,   rup -1,         rmm 0xbf800001
#
# @expect s0=0xa99aa s1=0x67676 s2=0xcbbcc s3=0x88787 s4=0xbaabb s5=0x56565
# @expect-freg fs0=1.0 fs1=1.0 fs2=1.0 fs3=0x3f800001 fs4=0x3f800001
# @expect-freg fs5=-1.0 fs6=-1.0 fs7=0xbf800001 fs8=-1.0 fs9=0xbf800001
# @expect-fflags 0x01
# @rars yes

    .data
vals:
    .float 1.5, -1.5, 3.5, -0.5, 2.7, -2.7, 1.0, -1.0
tiny:
    .word  0x33800000       # 2^-24

    .text
main:
    la   t0, vals
    li   s0, 0
    flw  ft0, 0(t0)
    fcvt.w.s t1, ft0, rne
    addi t1, t1, 8
    slli s0, s0, 4
    or   s0, s0, t1
    fcvt.w.s t1, ft0, rtz
    addi t1, t1, 8
    slli s0, s0, 4
    or   s0, s0, t1
    fcvt.w.s t1, ft0, rdn
    addi t1, t1, 8
    slli s0, s0, 4
    or   s0, s0, t1
    fcvt.w.s t1, ft0, rup
    addi t1, t1, 8
    slli s0, s0, 4
    or   s0, s0, t1
    fcvt.w.s t1, ft0, rmm
    addi t1, t1, 8
    slli s0, s0, 4
    or   s0, s0, t1
    li   s1, 0
    flw  ft0, 4(t0)
    fcvt.w.s t1, ft0, rne
    addi t1, t1, 8
    slli s1, s1, 4
    or   s1, s1, t1
    fcvt.w.s t1, ft0, rtz
    addi t1, t1, 8
    slli s1, s1, 4
    or   s1, s1, t1
    fcvt.w.s t1, ft0, rdn
    addi t1, t1, 8
    slli s1, s1, 4
    or   s1, s1, t1
    fcvt.w.s t1, ft0, rup
    addi t1, t1, 8
    slli s1, s1, 4
    or   s1, s1, t1
    fcvt.w.s t1, ft0, rmm
    addi t1, t1, 8
    slli s1, s1, 4
    or   s1, s1, t1
    li   s2, 0
    flw  ft0, 8(t0)
    fcvt.w.s t1, ft0, rne
    addi t1, t1, 8
    slli s2, s2, 4
    or   s2, s2, t1
    fcvt.w.s t1, ft0, rtz
    addi t1, t1, 8
    slli s2, s2, 4
    or   s2, s2, t1
    fcvt.w.s t1, ft0, rdn
    addi t1, t1, 8
    slli s2, s2, 4
    or   s2, s2, t1
    fcvt.w.s t1, ft0, rup
    addi t1, t1, 8
    slli s2, s2, 4
    or   s2, s2, t1
    fcvt.w.s t1, ft0, rmm
    addi t1, t1, 8
    slli s2, s2, 4
    or   s2, s2, t1
    li   s3, 0
    flw  ft0, 12(t0)
    fcvt.w.s t1, ft0, rne
    addi t1, t1, 8
    slli s3, s3, 4
    or   s3, s3, t1
    fcvt.w.s t1, ft0, rtz
    addi t1, t1, 8
    slli s3, s3, 4
    or   s3, s3, t1
    fcvt.w.s t1, ft0, rdn
    addi t1, t1, 8
    slli s3, s3, 4
    or   s3, s3, t1
    fcvt.w.s t1, ft0, rup
    addi t1, t1, 8
    slli s3, s3, 4
    or   s3, s3, t1
    fcvt.w.s t1, ft0, rmm
    addi t1, t1, 8
    slli s3, s3, 4
    or   s3, s3, t1
    li   s4, 0
    flw  ft0, 16(t0)
    fcvt.w.s t1, ft0, rne
    addi t1, t1, 8
    slli s4, s4, 4
    or   s4, s4, t1
    fcvt.w.s t1, ft0, rtz
    addi t1, t1, 8
    slli s4, s4, 4
    or   s4, s4, t1
    fcvt.w.s t1, ft0, rdn
    addi t1, t1, 8
    slli s4, s4, 4
    or   s4, s4, t1
    fcvt.w.s t1, ft0, rup
    addi t1, t1, 8
    slli s4, s4, 4
    or   s4, s4, t1
    fcvt.w.s t1, ft0, rmm
    addi t1, t1, 8
    slli s4, s4, 4
    or   s4, s4, t1
    li   s5, 0
    flw  ft0, 20(t0)
    fcvt.w.s t1, ft0, rne
    addi t1, t1, 8
    slli s5, s5, 4
    or   s5, s5, t1
    fcvt.w.s t1, ft0, rtz
    addi t1, t1, 8
    slli s5, s5, 4
    or   s5, s5, t1
    fcvt.w.s t1, ft0, rdn
    addi t1, t1, 8
    slli s5, s5, 4
    or   s5, s5, t1
    fcvt.w.s t1, ft0, rup
    addi t1, t1, 8
    slli s5, s5, 4
    or   s5, s5, t1
    fcvt.w.s t1, ft0, rmm
    addi t1, t1, 8
    slli s5, s5, 4
    or   s5, s5, t1

    flw  ft1, 24(t0)        # 1.0
    flw  ft2, 28(t0)        # -1.0
    flw  ft3, 32(t0)        # 2^-24
    fneg.s ft4, ft3         # -2^-24
    fadd.s fs0, ft1, ft3, rne
    fadd.s fs1, ft1, ft3, rtz
    fadd.s fs2, ft1, ft3, rdn
    fadd.s fs3, ft1, ft3, rup
    fadd.s fs4, ft1, ft3, rmm
    fadd.s fs5, ft2, ft4, rne
    fadd.s fs6, ft2, ft4, rtz
    fadd.s fs7, ft2, ft4, rdn
    fadd.s fs8, ft2, ft4, rup
    fadd.s fs9, ft2, ft4, rmm

    li   a7, 10
    ecall
