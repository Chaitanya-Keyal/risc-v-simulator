# Comparisons with infinite operands: -inf is below every finite value and
# +inf above it, infinities of the same sign are equal, and none of these
# comparisons raises a flag. Each result is shifted into s0 (first in the
# highest bit):
#   flt -inf,-max  flt -max,-inf  fle inf,max  fle max,inf  flt 1,inf
#   flt -inf,-1    feq -inf,-inf  flt max,inf  flt inf,max  fle -inf,-max
#   flt -inf,inf   feq inf,-inf
#   expected bits: 1 0 0 1 1 1 1 1 0 1 1 0
#
# RARS 1.6 evaluates flt/fle with infinite operands incorrectly (for
# example it reports flt(-inf, inf) = 0), so this file is @rars no and the
# expectations follow IEEE-754 / the RISC-V spec.
#
# @expect s0=0x9f6
# @expect-fflags 0x00
# @rars no

    .data
vals:
    .word 0xff800000        # 0: -inf
    .word 0xff7fffff        # 4: -FLT_MAX
    .word 0x7f800000        # 8: +inf
    .word 0x7f7fffff        # 12: FLT_MAX
    .word 0x3f800000        # 16: 1.0
    .word 0xbf800000        # 20: -1.0

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # -inf
    flw  ft1, 4(t0)         # -FLT_MAX
    flw  ft2, 8(t0)         # +inf
    flw  ft3, 12(t0)        # FLT_MAX
    flw  ft4, 16(t0)        # 1.0
    flw  ft5, 20(t0)        # -1.0

    li   s0, 0
    flt.s  t1, ft0, ft1
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft1, ft0
    slli s0, s0, 1
    or   s0, s0, t1
    fle.s  t1, ft2, ft3
    slli s0, s0, 1
    or   s0, s0, t1
    fle.s  t1, ft3, ft2
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft4, ft2
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft0, ft5
    slli s0, s0, 1
    or   s0, s0, t1
    feq.s  t1, ft0, ft0
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft3, ft2
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft2, ft3
    slli s0, s0, 1
    or   s0, s0, t1
    fle.s  t1, ft0, ft1
    slli s0, s0, 1
    or   s0, s0, t1
    flt.s  t1, ft0, ft2
    slli s0, s0, 1
    or   s0, s0, t1
    feq.s  t1, ft2, ft0
    slli s0, s0, 1
    or   s0, s0, t1

    li   a7, 10
    ecall
