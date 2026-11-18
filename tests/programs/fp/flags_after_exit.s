# Instructions behind the exit ecall never run, but in the pipeline they may
# already have been through EX, where FP flags are raised (fcsr lives in
# EX). The fdiv.s by zero right after the exit is one: when the ecall ends
# the program in WB, what it did to fcsr must be taken back, so fcsr ends as
# in the single-cycle model: no flag at all.
#
# @expect a7=10
# @expect-fflags 0x00
# @expect-freg ft3=0x00000000

.text
main:
    li   t0, 1
    fcvt.s.w ft1, t0        # 1.0, exact
    li   a7, 10
    ecall                   # exit
    fdiv.s ft3, ft1, ft2    # 1 / 0: would raise DZ
    fsqrt.s ft3, ft1        # would raise nothing, but must not run either
    nop
