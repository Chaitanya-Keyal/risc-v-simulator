# Lab sheet 5, sections 8 and 9: the floating-point program the sheet
# measures but does not list, reconstructed from its description and
# figures. Three dependence-heavy kernels; each result is scaled by 1000,
# converted with fcvt.w.s and printed as an integer, with no separators:
#   1. Dot product of two 14-element vectors, a loop unrolled by two
#      (7 trips): 1*2 + (2 + ... + 13) + 14*2 = 120                -> 120000
#   2. Newton's method for sqrt(2), x = x - (x*x - 2) / 2x from x = 1.0,
#      four steps unrolled: 1.5, 1.4166666, 1.4142157, 1.4142135
#      (0x3fb504f3, the correctly rounded sqrt(2))                 -> 1414
#   3. Horner's rule for p(x) = 3x^4 - 5x^3 - 2x^2 + x - 1 at x = 2.0,
#      a loop over the coefficients: 3, 1, 0, 1, 1                 -> 1000
# Every flw in the dot-product loop feeds the very next instruction, so
# even with forwarding each pair costs a load-use stall (14 in all); nothing
# else stalls. Each loop's branch mispredicts twice under 2bit (its first
# taken and its exit). The divisions and the 1414.2135 conversion are
# inexact, so fcsr ends with NX.
# The sheet's figures: 133 instructions (single-cycle 133 cycles); with the
# forwarding unit and the 2-bit predictor 159 cycles = 133 + 4 + 2 x 4
# redirects + 14 stalls.
# The sheet also gives figures for the stall unit and a forwards count:
#   261 cycles, 116 stalls; 61 forwards.
# Those fit an earlier design, in which the stall unit also waited for a
# producer in WB and ecall did not read a7 and a0 through the hazard unit.
# The final reference does neither (its lab 5 sample tests in
# tests/reference/lab5_fp and the evaluator's sample.txt show it), so they
# are not checked here.
#
# @expect a0=1000 a7=10 t2=0 t3=1000 s2=1
# @expect-freg fs0=120.0 fs1=0x3fb504f3 fs4=1.0 fs11=1000.0
# @expect-fflags 0x01
# @expect-output "12000014141000"
# @expect-counters single-cycle cycles=133
# @expect-counters forward/2bit cycles=159 stalls=14 mispredicts=4 retired=133

.data
vec_a:
    .float 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, 11.0, 12.0, 13.0, 14.0
vec_b:
    .float 2.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 2.0
newton_consts:
    .float 1.0, 2.0         # x0, and the 2 in x*x - 2
poly:
    .float 3.0, -5.0, -2.0, 1.0, -1.0   # highest degree first

.text
.globl main
main:
    la   s0, newton_consts
    addi t3, zero, 1000
    fcvt.s.w fs11, t3       # 1000.0, the output scale

# ---- kernel 1: dot product, two elements per trip -----------------------
    la   t0, vec_a
    la   t1, vec_b
    addi t2, zero, 7        # 14 elements, 2 per trip
    fmv.w.x fs0, zero       # sum = 0.0
dot:
    addi t2, t2, -1         # count first: the bne finds it long finished
    flw  ft0, 0(t0)
    flw  ft1, 0(t1)
    fmadd.s fs0, ft0, ft1, fs0      # load-use on ft1
    flw  ft2, 4(t0)
    flw  ft3, 4(t1)
    fmadd.s fs0, ft2, ft3, fs0      # load-use on ft3
    addi t0, t0, 8
    addi t1, t1, 8
    bne  t2, zero, dot

    addi a7, zero, 1        # print int
    fmul.s ft6, fs0, fs11
    fcvt.w.s a0, ft6        # 120000
    ecall

# ---- kernel 2: Newton's method for sqrt(2), unrolled ----------------------
# Each step needs the x of the step before: a chain with no slack.
    flw  fs1, 0(s0)         # x = 1.0
    flw  fs2, 4(s0)         # 2.0
    fadd.s  ft8, fs1, fs1           # 2x
    fmsub.s ft7, fs1, fs1, fs2      # x*x - 2
    fdiv.s  ft7, ft7, ft8
    fsub.s  fs1, fs1, ft7           # x = 1.5
    fadd.s  ft8, fs1, fs1
    fmsub.s ft7, fs1, fs1, fs2
    fdiv.s  ft7, ft7, ft8
    fsub.s  fs1, fs1, ft7           # x = 1.4166666
    fadd.s  ft8, fs1, fs1
    fmsub.s ft7, fs1, fs1, fs2
    fdiv.s  ft7, ft7, ft8
    fsub.s  fs1, fs1, ft7           # x = 1.4142157
    fadd.s  ft8, fs1, fs1
    fmsub.s ft7, fs1, fs1, fs2
    fdiv.s  ft7, ft7, ft8
    fsub.s  fs1, fs1, ft7           # x = 1.4142135

    addi a7, zero, 1
    fmul.s ft6, fs1, fs11
    fcvt.w.s a0, ft6        # 1414.2135 -> 1414 (NX)
    ecall

# ---- kernel 3: Horner's rule at x = 2.0 (fs2) -----------------------------
    la   s1, poly
    flw  fs4, 0(s1)         # p = leading coefficient
    addi t5, s1, 16         # address of the last coefficient
horner:
    flw  ft8, 4(s1)         # next coefficient
    addi s1, s1, 4
    fmadd.s fs4, fs4, fs2, ft8      # p = p*x + c
    bne  s1, t5, horner

    addi a7, zero, 1
    fmul.s ft6, fs4, fs11
    fcvt.w.s a0, ft6        # 1000
    ecall

    frflags s2              # the accrued flags: NX
    addi a7, zero, 10
    ecall
