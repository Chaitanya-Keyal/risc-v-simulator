# fcvt.s.w / fcvt.s.wu (int -> float). Integers above 2^24 do not all fit
# in a 24-bit significand, so they round (and raise inexact):
#   16777217 = 2^24 + 1 is a tie: rne keeps the even 2^24, rup goes up
#   16777219 is a tie between 16777218 (odd significand) and 16777220 (even)
#   2147483647 rounds to 2^31;  -2^31 and 2^31 (unsigned) are exact
#   0xffffffff unsigned rounds to 2^32 (rtz: the largest float below it)
#
# @expect-freg fs0=0x4b800000 fs1=0x4b800001 fs2=0x4b800002 fs3=0xcf000000
# @expect-freg fs4=0x4f000000 fs5=0.0 fs6=-1.0 fs7=0x4f800000 fs8=0x4f7fffff
# @expect-freg fs9=0x4f000000 fs10=0x4f000000 fs11=7.0
# @expect s0=1 s1=1 s2=1 s3=0
# @expect-fflags 0x01
# @rars yes

    .text
main:
    li   t0, 16777217
    fcvt.s.w fs0, t0        # tie -> even (2^24)
    frflags s0              # inexact
    fsflags zero
    fcvt.s.w fs1, t0, rup
    li   t0, 16777219
    fcvt.s.w fs2, t0        # tie -> 16777220
    li   t0, 0x80000000
    fcvt.s.w fs3, t0        # -2^31, exact
    frflags s1              # the rup and tie conversions were inexact: 1
    fsflags zero
    li   t0, 0x7fffffff
    fcvt.s.w fs4, t0        # rounds up to 2^31
    frflags s2
    fsflags zero
    fcvt.s.w fs5, zero
    li   t0, -1
    fcvt.s.w fs6, t0
    frflags s3              # both exact: 0
    fcvt.s.wu fs7, t0       # 0xffffffff -> 2^32
    fcvt.s.wu fs8, t0, rtz  # -> 0x4f7fffff
    li   t0, 0x80000000
    fcvt.s.wu fs9, t0       # 2^31 exactly
    li   t0, 0x80000001
    fcvt.s.wu fs10, t0      # rounds to 2^31
    li   t0, 7
    fcvt.s.wu fs11, t0

    li   a7, 10
    ecall
