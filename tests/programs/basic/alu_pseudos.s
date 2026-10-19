# ALU pseudo-instructions and wrap-around arithmetic.
# not = xori -1, neg = sub from zero, seqz = sltiu 1, snez = sltu from zero,
# sltz = slt with zero, sgtz = slt zero, mv = addi 0. Overflow simply wraps
# modulo 2^32: there are no overflow traps in RISC-V.
#
# @expect s0=-6 s1=-5 s2=1 s3=0 s4=0 s5=1 s6=1 s7=0 s8=5
# @expect a0=0x80000000 a1=0x7fffffff a2=-2 a3=0x80000000 a4=0 a5=0xfffffffe
# @rars yes

    .text
main:
    li   t0, 5
    not  s0, t0             # ~5 = -6
    neg  s1, t0             # -5
    seqz s2, zero           # 1
    seqz s3, t0             # 0
    snez s4, zero           # 0
    snez s5, t0             # 1
    li   t1, -3
    sltz s6, t1             # -3 < 0
    sgtz s7, t1             # -3 > 0 is false
    mv   s8, t0

    li   t2, 0x7fffffff
    addi a0, t2, 1          # INT_MAX + 1 wraps to INT_MIN
    li   t3, 0x80000000
    addi a1, t3, -1         # INT_MIN - 1 wraps to INT_MAX
    li   t4, -1
    add  a2, t4, t4         # -1 + -1 = -2
    neg  a3, t3             # -INT_MIN overflows back to INT_MIN
    add  a4, t2, t3         # INT_MAX + INT_MIN = -1 ...
    addi a4, a4, 1          # ... + 1 = 0
    add  a5, t2, t2         # 0x7fffffff * 2 = 0xfffffffe

    li   a7, 10
    ecall
