# Single-precision dot product with an fmadd.s accumulator, and the same
# dot product with separate fmul.s/fadd.s. All values are short binary
# fractions, so both give exactly 3.5:
#   0.5*2 + 1.5*-1 + -2*0.5 + 4*0.75 + 0.25*8 = 1 - 1.5 - 1 + 3 + 2 = 3.5
# The only inexact step is the final fcvt.w.s of 3.5 to 3 (rtz), so the
# accrued flags are just NX.
#
# @expect-freg fs0=3.5 fs1=3.5
# @expect s0=1 s1=3
# @expect-fflags 0x01
# @rars yes

    .data
x:
    .float 0.5, 1.5, -2.0, 4.0, 0.25
y:
    .float 2.0, -1.0, 0.5, 0.75, 8.0

    .text
main:
    la   t0, x
    la   t1, y
    li   t2, 5
    fmv.w.x fs0, zero       # fused accumulator
    fmv.w.x fs1, zero       # unfused accumulator
loop:
    flw  ft0, 0(t0)
    flw  ft1, 0(t1)
    fmadd.s fs0, ft0, ft1, fs0
    fmul.s ft2, ft0, ft1
    fadd.s fs1, fs1, ft2
    addi t0, t0, 4
    addi t1, t1, 4
    addi t2, t2, -1
    bnez t2, loop
    feq.s s0, fs0, fs1      # the two agree exactly
    fcvt.w.s s1, fs0, rtz   # 3 (inexact: the .5 is dropped)

    li   a7, 10
    ecall
