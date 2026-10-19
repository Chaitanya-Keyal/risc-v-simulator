# Independent integer and floating-point work interleaved in one loop,
# with FP comparisons steering branches every iteration.
# For i = 1..20: s0 += i, fs0 += i * 0.5, count the iterations where the
# running fs0 exceeds 50.0 (i(i+1)/4 > 50 from i = 14 on: 7 iterations),
# and count the odd i.
#
# @expect s0=210 s1=7 s2=105 s3=10
# @expect-freg fs0=105.0
# @rars yes

    .data
consts:
    .float 0.5, 50.0

    .text
main:
    la   t0, consts
    flw  ft0, 0(t0)         # 0.5
    flw  ft1, 4(t0)         # 50.0
    fmv.w.x fs0, zero       # running FP sum
    li   s0, 0              # running integer sum
    li   s1, 0              # iterations with fs0 > 50
    li   s3, 0              # odd i
    li   t1, 1              # i
    li   t2, 20
loop:
    add  s0, s0, t1
    fcvt.s.w ft2, t1
    andi t3, t1, 1
    fmadd.s fs0, ft2, ft0, fs0  # fs0 += i * 0.5
    beqz t3, even
    addi s3, s3, 1
even:
    flt.s t4, ft1, fs0      # 50 < fs0 ?
    add  s1, s1, t4
    addi t1, t1, 1
    ble  t1, t2, loop
    fcvt.w.s s2, fs0

    li   a7, 10
    ecall
