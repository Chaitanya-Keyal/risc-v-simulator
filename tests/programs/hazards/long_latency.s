# Long-latency operations (divides, square roots, multiplies) mixed with
# short ones. In a pipeline with multi-cycle functional units, later short
# instructions can finish first, so the simulator must still produce the
# results of in-order execution:
#   1. RAW: an fadd waits for the fdiv it depends on, while independent
#      integer work goes ahead
#   2. WAW: a slow fdiv and then a fast fadd write the same register; the
#      fadd is later in program order, so its value must be the final one
#   3. WAR: a register read by a slow fdiv is overwritten right after; the
#      divide must still use the old value
#   4. back-to-back divides/square roots (one divider) with a dependence
#   5. the same three hazards on integer div/rem/mul
#
# @expect s0=6 s1=5 s2=28 s3=0x40000000 s4=6561 s5=14
# @expect-freg fs0=5.0 fs1=4.0 fs2=5.0 fs3=200.0 fs4=25.0 fs5=5.0 fs6=5.0
# @rars yes

    .data
vals:
    .float 10.0, 4.0, 3.0, 2.0, 100.0

    .text
main:
    la   t0, vals
    flw  ft0, 0(t0)         # 10
    flw  ft1, 4(t0)         # 4
    flw  ft2, 8(t0)         # 3
    flw  ft3, 12(t0)        # 2
    flw  ft4, 16(t0)        # 100

    fdiv.s ft5, ft0, ft1    # 2.5, slow
    li   s0, 0
    addi s0, s0, 1          # independent integer work
    addi s0, s0, 2
    addi s0, s0, 3
    fadd.s fs0, ft5, ft5    # RAW on the divide: 5.0

    fdiv.s fs1, ft4, ft2    # slow write of fs1 (33.33...)
    fadd.s fs1, ft3, ft3    # fast, later write of fs1: 4.0 wins

    fmv.s  ft6, ft0         # ft6 = 10
    fdiv.s fs2, ft6, ft3    # reads ft6 = 10: 5.0
    fadd.s ft6, ft4, ft4    # then ft6 = 200
    fmv.s  fs3, ft6

    fdiv.s  fs4, ft4, ft1   # 25
    fsqrt.s fs5, fs4        # needs fs4: 5
    fdiv.s  fs6, ft0, ft3   # independent, but shares the divider: 5

    li   t1, 100
    li   t2, 7
    div  t3, t1, t2         # slow write of t3 (14)
    addi t3, zero, 5        # fast, later write: 5 wins
    mv   s1, t3
    div  t4, t1, t2         # 14
    rem  t5, t1, t2         # 2
    mul  t6, t4, t5         # needs both: 28
    mv   s2, t6
    mv   s5, t4

    fdiv.s ft7, ft1, ft3    # 2.0
    fsw  ft7, 0(t0)
    lw   s3, 0(t0)          # 0x40000000

    li   t1, 3
    mul  t1, t1, t1         # 9
    mul  t1, t1, t1         # 81
    mul  t1, t1, t1         # 6561
    mv   s4, t1

    li   a7, 10
    ecall
