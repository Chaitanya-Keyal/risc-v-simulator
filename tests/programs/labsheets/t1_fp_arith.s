# Lab sheet 5's t1_fp_arith.s, reconstructed from the sheet's description and
# figures: the RV32F arithmetic (fadd, fsub, fmul, fdiv, fsqrt and the four
# fused multiply-adds) on x = 1.5, y = 4.0, z = 0.25, w = 3.0, with loads,
# stores and moves between the register files, and the results checked
# against each other with feq.s. Only the division is inexact, so the flags
# end as NX. It contains the sheet's load-use pair (flw fs0 -> fmul.s fs1,
# fs0, fs0, the program's single stall) and its fadd -> fmul chain.
# The sheet's figures: 36 instructions; with the forwarding unit 41 cycles
# and 1 stall (36 + 4 + 1); single-cycle 36.
# The sheet also gives figures for the stall unit and a forwards count:
#   56 cycles, 16 stalls; 11 forwards.
# Those fit an earlier design, in which the stall unit also waited for a
# producer in WB and ecall did not read a7 and a0 through the hazard unit.
# The final reference does neither (its lab 5 sample tests in
# tests/reference/lab5_fp and the evaluator's sample.txt show it), so they
# are not checked here.
#
# @expect t0=1 t1=1 t2=1 t3=1 a1=0x40200000 a2=0x3f155555 a3=0 a4=0x41480000 a7=10
# @expect-freg fs0=0x3fc00000 fs1=0x40100000 fs5=0x40c80000 fs6=0x421c4000
# @expect-freg fs7=0x40200000 fs8=0x3fe00000 fs9=0x3f155555 fs10=0xbfe00000
# @expect-freg fa0=0x40c80000 fa1=0x40b80000 fa2=0xc0b80000 fa3=0xc0c80000
# @expect-freg ft0=0x00000000 ft1=0x41480000 ft2=0x421c4000 ft3=0x40c80000
# @expect-freg ft4=0x40200000 ft5=0x3fe00000 fs11=0x00000000
# @expect-fflags 0x01
# @expect-counters single-cycle cycles=36
# @expect-counters forward/2bit cycles=41 stalls=1 retired=36

.data
vals:
    .float 1.5, 4.0, 0.25, 3.0  # x, y, z, w
out:
    .word 0, 0                  # two results stored back
.text
.globl main
main:
    la       a0, vals
    flw      fs2, 4(a0)         # y = 4.0
    flw      fs0, 0(a0)         # x = 1.5
    fmul.s   fs1, fs0, fs0      # x*x = 2.25 (load-use: the one stall)
    flw      fs3, 8(a0)         # z = 0.25
    flw      fs4, 12(a0)        # w = 3.0

    # the basic operations
    fadd.s   fs5, fs1, fs2      # x*x + y = 6.25
    fmul.s   fs6, fs5, fs5      # 6.25^2 = 39.0625 (both operands forwarded)
    fsqrt.s  fs7, fs5           # sqrt(6.25) = 2.5, exact
    fsub.s   fs8, fs2, fs1      # y - x*x = 1.75
    fdiv.s   fs9, fs8, fs4      # 1.75 / 3 = 0.5833333 (inexact: NX)
    fneg.s   fs10, fs8          # -1.75

    # the four fused multiply-adds, one rounding each
    fmadd.s  fa0, fs0, fs2, fs3 #   x*y  + z =  6.25
    fmsub.s  fa1, fs0, fs2, fs3 #   x*y  - z =  5.75
    fnmsub.s fa2, fs0, fs2, fs3 # -(x*y) + z = -5.75
    fnmadd.s fa3, fs0, fs2, fs3 # -(x*y) - z = -6.25

    # store, reload, move and check
    fsw      fs6, 16(a0)        # out[0] = 39.0625
    fsw      fs9, 20(a0)        # out[1] = 0.5833333
    feq.s    t0, fa0, fs5       # x*y + z == x*x + y: 1
    fadd.s   ft0, fa1, fa2      # 5.75 + -5.75 = +0
    fsub.s   ft1, fa0, fa3      # 6.25 - -6.25 = 12.5
    flw      ft2, 16(a0)        # out[0] read back
    fmul.s   ft3, fs7, fs7      # 2.5^2 = 6.25
    fmul.s   ft5, fs9, fs4      # 0.5833333 * 3 rounds (a tie, to even) to 1.75
    fmv.x.w  a1, fs7            # bits of 2.5
    feq.s    t1, ft2, fs6       # the stored value came back unchanged: 1
    feq.s    t2, ft3, fs5       # sqrt(6.25)^2 == 6.25: 1
    feq.s    t3, ft5, fs8       # (1.75 / 3) * 3 == 1.75: 1
    fmv.x.w  a2, fs9            # bits of 0.5833333
    fmv.x.w  a3, ft0            # bits of +0
    fmv.x.w  a4, ft1            # bits of 12.5
    fmv.w.x  ft4, a1            # and 2.5 back into an f register
    fadd.s   fs11, fs10, fs8    # -1.75 + 1.75 = +0

    addi a7, zero, 10
    ecall
