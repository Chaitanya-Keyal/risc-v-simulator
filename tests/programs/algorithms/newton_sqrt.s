# Newton's method for sqrt(2) in single precision: x = (x + 2/x) / 2 from
# x = 1.0. Each iteration roughly doubles the correct digits; by the
# fourth iteration x stops changing at 0x3fb504f3, which equals the
# correctly rounded fsqrt.s(2.0). The loop runs until x stops changing.
#   x1 = 1.5, x2 = 0x3fb55556, x3 = 0x3fb50505, x4 = x5 = 0x3fb504f3
#
# @expect s0=5 s1=1
# @expect-freg fs0=0x3fb504f3 fs1=0x3fb504f3 fs2=1.5
# @rars yes

    .data
consts:
    .float 1.0, 2.0, 0.5

    .text
main:
    la   t0, consts
    flw  fs0, 0(t0)         # x = 1.0
    flw  ft1, 4(t0)         # 2.0
    flw  ft2, 8(t0)         # 0.5
    li   s0, 0              # iterations run
iterate:
    fdiv.s ft3, ft1, fs0    # 2 / x
    fadd.s ft3, fs0, ft3    # x + 2/x
    fmul.s ft4, ft3, ft2    # half of it
    addi s0, s0, 1
    li   t1, 1
    bne  s0, t1, not_first
    fmv.s fs2, ft4          # keep x1 = 1.5
not_first:
    feq.s t2, ft4, fs0      # converged when x no longer changes
    fmv.s fs0, ft4
    beqz t2, iterate
    fsqrt.s fs1, ft1
    feq.s s1, fs0, fs1

    li   a7, 10
    ecall
