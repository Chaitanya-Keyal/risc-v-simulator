# Invalid conversions raise ONLY the invalid flag (0x10), never inexact on
# top of it, even when the input has a fractional part (IEEE-754: an
# invalid operation does not also signal inexact; Berkeley SoftFloat, the
# RISC-V reference model, behaves the same). Valid inexact conversions
# raise only inexact (0x01). Flags are packed 8 bits at a time into a2/a3.
#
#   fcvt.wu.s -3.7 (rne)  -> rounds to -4: 0, NV
#   fcvt.wu.s -0.3 (rdn)  -> rounds to -1: 0, NV
#   fcvt.wu.s -0.7 (rne)  -> rounds to -1: 0, NV
#   fcvt.wu.s -0.5 (rmm)  -> rounds to -1: 0, NV
#   fcvt.wu.s -0.5 (rne)  -> the tie rounds to (-)0: 0, NX only
#   fcvt.wu.s -0.3 (rtz)  -> 0, NX only
#   fcvt.wu.s 4294967295.5 cannot occur (floats that large are integers),
#   so the only fractional invalid cases are negative ones like the above.
#
# RARS 1.6 reports NV|NX for the invalid ones, so this file is @rars no.
#
# @expect s0=0 s1=0 s2=0 s3=0 s4=0 s5=0
# @expect a2=0x10101010 a3=0x0101
# @expect-fflags 0x00
# @rars no

    .data
vals:
    .float -3.7, -0.3, -0.7, -0.5

    .text
main:
    la   t0, vals
    li   a2, 0
    li   a3, 0
    flw  ft0, 0(t0)
    fcvt.wu.s s0, ft0, rne
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 4(t0)
    fcvt.wu.s s1, ft0, rdn
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 8(t0)
    fcvt.wu.s s2, ft0, rne
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 12(t0)
    fcvt.wu.s s3, ft0, rmm
    frflags t1
    fsflags zero
    slli a2, a2, 8
    or   a2, a2, t1
    flw  ft0, 12(t0)
    fcvt.wu.s s4, ft0, rne
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1
    flw  ft0, 4(t0)
    fcvt.wu.s s5, ft0, rtz
    frflags t1
    fsflags zero
    slli a3, a3, 8
    or   a3, a3, t1

    li   a7, 10
    ecall
