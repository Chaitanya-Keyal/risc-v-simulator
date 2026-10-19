# RV32M corner cases, which never trap in RISC-V:
#   x / 0  = -1 (all ones) for div and divu, x % 0 = x for rem and remu
#   INT_MIN / -1 = INT_MIN (overflow) and INT_MIN % -1 = 0
#
# @expect s0=-1 s1=-1 s2=1234 s3=1234 s4=-1 s5=-7 s6=0xffffffff s7=0xfffffff9
# @expect a0=0x80000000 a1=0 a2=0 a3=0x80000000 a4=-1 a5=0
# @rars yes

    .text
main:
    li   t0, 1234
    li   t1, -7
    div  s0, t0, zero
    divu s1, t0, zero
    rem  s2, t0, zero
    remu s3, t0, zero
    div  s4, t1, zero       # still -1 for a negative dividend
    rem  s5, t1, zero       # the dividend comes back
    divu s6, t1, zero
    remu s7, t1, zero

    li   t2, 0x80000000     # INT_MIN
    li   t3, -1
    div  a0, t2, t3         # overflow: INT_MIN
    rem  a1, t2, t3         # 0
    divu a2, t2, t3         # 0x80000000 / 0xffffffff = 0
    remu a3, t2, t3         # remainder is the dividend
    div  a4, zero, zero     # 0 / 0 = -1
    rem  a5, zero, zero     # 0 % 0 = 0

    li   a7, 10
    ecall
