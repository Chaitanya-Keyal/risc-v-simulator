# RV32M multiplies. mul keeps the low 32 bits of the product (the same for
# signed and unsigned). The high half depends on how the operands are read:
# mulh signed x signed, mulhu unsigned x unsigned, mulhsu signed x unsigned.
#
# @expect s0=-21 s1=0x242d2080 s2=0x80000000
# @expect s3=0xf8cc93d6 s4=0x0b00ea4e s5=0x0b00ea4e
# @expect s6=0x40000000 s7=0 s8=-1 s9=0
# @expect a0=0xfffffffe a1=1 a2=-1 a3=1 a4=0x80000000 a5=-1
# @rars yes

    .text
main:
    li   t0, 7
    li   t1, -3
    mul  s0, t0, t1         # -21
    li   t2, 0x12345678
    li   t3, 0x9abcdef0
    mul  s1, t2, t3         # low half of the 64-bit product
    li   t4, 0x80000000     # INT_MIN
    li   t5, -1
    mul  s2, t4, t5         # INT_MIN * -1 overflows back to INT_MIN

    mulh   s3, t2, t3       # 0x9abcdef0 is negative when signed
    mulhu  s4, t2, t3
    mulhsu s5, t2, t3       # rs1 positive, so same as mulhu

    mulh s6, t4, t4         # (-2^31)^2 = 2^62: high half 0x40000000
    mulh s7, t4, t5         # 2^31 still fits in the low half: high is 0
    li   t6, -2
    li   a6, 3
    mulh s8, t6, a6         # -6: high half is all ones
    mulh s9, t5, t5         # (-1) * (-1) = 1

    mulhu  a0, t5, t5       # 0xffffffff^2 = 0xfffffffe_00000001
    li     a6, 2
    mulhu  a1, t4, a6       # 2^31 * 2 = 2^32
    mulhsu a2, t5, t5       # -1 * 4294967295 = -4294967295
    mulhsu a3, a6, t5       # 2 * 4294967295 = 0x1_fffffffe
    mulhsu a4, t4, t5       # -2^31 * (2^32 - 1)
    li     a6, -3
    li     a7, 5
    mulhsu a5, a6, a7       # -15: high half is all ones

    li   a7, 10
    ecall
