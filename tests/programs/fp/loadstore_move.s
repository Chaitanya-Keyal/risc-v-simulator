# flw/fsw and fmv.x.w/fmv.w.x move raw bit patterns without any
# conversion: NaN payloads and signaling NaNs survive unchanged (only
# arithmetic produces the canonical NaN), and no flags are raised.
# Also covers .float data and negative load/store offsets.
#
# @expect s0=0x7f800001 s1=0xffc12345 s2=0x80000000 s3=0xc0200000 s4=0x3a83126f
# @expect s5=0x00000001 s6=0x00800000 s7=0x7f800001 s8=0x12345678
# @expect-freg fs0=-2.5 fs1=0x7f800001 fs2=0xffc12345
# @expect-fflags 0x00
# @rars yes

    .data
vals:
    .float -2.5, 0.001, 1e-45, 1.17549435e-38
nans:
    .word  0x7f800001       # signaling NaN
    .word  0xffc12345       # negative quiet NaN with a payload
buf:
    .space 16

    .text
main:
    la   t0, nans
    flw  fs1, 0(t0)         # sNaN loads as is
    flw  fs2, 4(t0)
    fmv.x.w s0, fs1
    fmv.x.w s1, fs2
    li   t1, 0x80000000
    fmv.w.x ft0, t1         # -0.0 from integer bits
    fmv.x.w s2, ft0

    la   t2, vals
    flw  fs0, 0(t2)         # -2.5
    fmv.x.w s3, fs0
    flw  ft1, 4(t2)         # 0.001 is not exact: 0x3a83126f
    fmv.x.w s4, ft1
    flw  ft2, 8(t2)         # 1e-45 rounds to the smallest subnormal
    fmv.x.w s5, ft2
    flw  ft3, 12(t2)        # FLT_MIN
    fmv.x.w s6, ft3

    la   t3, buf
    addi t3, t3, 8          # point into the middle of buf
    fsw  fs1, -8(t3)        # negative offset: buf[0]
    lw   s7, -8(t3)         # the sNaN bits went to memory unchanged
    li   t4, 0x12345678
    fmv.w.x ft4, t4         # arbitrary integer bits round-trip too
    fsw  ft4, 4(t3)         # buf[12]
    flw  ft5, 4(t3)
    fmv.x.w s8, ft5

    li   a7, 10
    ecall
