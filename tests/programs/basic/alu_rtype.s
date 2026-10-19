# R-type ALU instructions: add sub sll slt sltu xor srl sra or and.
# Register shifts use only the low 5 bits of rs2, so a shift by 36 is a
# shift by 4 and a shift by 32 leaves the value unchanged.
#
# @expect s0=-5 s1=9 s2=-56 s3=1 s4=0 s5=0x7ffffffc s6=-4
# @expect a0=0x02040608 a1=0x1f3f5f7f a2=0x1d3b5977 a3=0x23456780
# @expect a4=1 a5=-1 a6=0x12345678 s7=1 s8=0 s9=0 s10=1 s11=0x80000000
# @rars yes

    .text
main:
    li   t0, 2
    li   t1, -7
    add  s0, t0, t1         # 2 + -7 = -5
    sub  s1, t0, t1         # 2 - -7 = 9
    li   t2, 3
    sll  s2, t1, t2         # -7 << 3 = -56
    slt  s3, t1, t0         # signed: -7 < 2
    sltu s4, t1, t0         # unsigned: 0xfffffff9 < 2 is false
    li   t2, 33             # shift amount 33 & 31 = 1
    srl  s5, t1, t2         # logical: zero fills the top bit
    sra  s6, t1, t2         # arithmetic: -7 >> 1 = -4 (rounds down)

    li   t3, 0x12345678
    li   t4, 0x0f0f0f0f
    and  a0, t3, t4
    or   a1, t3, t4
    xor  a2, t3, t4
    li   t2, 36             # 36 & 31 = 4
    sll  a3, t3, t2
    li   t5, 0x80000000
    li   t2, 31
    srl  a4, t5, t2         # 0x80000000 >> 31 = 1
    sra  a5, t5, t2         # sign bit copied everywhere: -1
    li   t2, 32             # 32 & 31 = 0: no shift
    sll  a6, t3, t2

    li   t6, 0x7fffffff     # INT_MAX
    slt  s7, t5, t6         # INT_MIN < INT_MAX (signed)
    sltu s8, t5, t6         # 0x80000000 < 0x7fffffff is false (unsigned)
    slt  s9, t6, t6         # equal is not less
    sltu s10, zero, t6      # 0 < anything nonzero (this is snez)
    add  s11, t6, t0        # INT_MAX + 2 wraps...
    addi s11, s11, -1       # ... to INT_MIN after the -1

    li   a7, 10
    ecall
