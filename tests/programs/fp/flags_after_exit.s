# Instructions behind the exit ecall never run. The pipeline has fetched
# the fdiv.s by zero by the time the ecall is in EX, but an exit there
# squashes everything younger, so nothing behind it ever reaches EX, where
# the FP flags are raised: fcsr ends without any flag and ft3 stays 0, as
# in the single-cycle model.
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
