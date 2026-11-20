# Dependent floating-point instructions, each consuming the previous
# result immediately: FP load-use (flw then fadd), a chain through fadd,
# fmul, fsub, fdiv, fsqrt and fmadd, and the crossings between the register
# files (fcvt, fmv, an FP compare feeding a branch, fsw followed by an
# integer lw).
#
#   1.5 -> +1.5 = 3.0 -> ^2 = 9.0 -> -1.5 = 7.5 -> /3 = 2.5
#   sqrt(9) = 3.0;  2.5 * 2.5 + 3.0 = 9.25 (0x41140000)
#   fcvt.w.s(9.25) = 9 -> +1 = 10 -> 10.0 + 9.25 = 19.25 (0x419a0000)
#
# @expect s0=0x41140000 s1=9 s2=10 s3=1 s4=1 s5=0x419a0000 s6=0xc19a0000 s7=0
# @expect-freg ft8=19.25 ft10=-19.25

    .data
vals:
    .float 1.5

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 1.5
    fadd.s ft1, ft0, ft0    # FP load-use: 3.0
    fmul.s ft2, ft1, ft1    # 9.0
    fsub.s ft3, ft2, ft0    # 7.5
    fdiv.s ft4, ft3, ft1    # 2.5
    fsqrt.s ft5, ft2        # 3.0
    fmadd.s ft6, ft4, ft4, ft5  # 9.25
    fmv.x.w s0, ft6         # FP -> integer register right away
    fcvt.w.s s1, ft6        # 9
    addi s2, s1, 1          # 10
    fcvt.s.w ft7, s2        # integer -> FP right away
    fadd.s ft8, ft7, ft6    # 19.25
    feq.s s3, ft8, ft8      # 1
    flt.s s4, ft6, ft8      # 1
    li   s7, 0
    bne  s4, zero, ok       # branch on an FP comparison result
    li   s7, 1              # not reached
ok:
    fsw  ft8, 0(t0)         # store an FP result ...
    lw   s5, 0(t0)          # ... and read its bits as an integer
    flw  ft9, 0(t0)
    fneg.s ft10, ft9        # FP load-use again
    fmv.x.w s6, ft10

    li   a7, 10
    ecall
