# I-type ALU instructions: addi slti sltiu xori ori andi slli srli srai.
# The 12-bit immediate is always sign-extended, also for sltiu (which then
# compares unsigned), xori, ori and andi.
#
# @expect s0=2047 s1=-2048 s2=1 s3=0 s4=1 s5=0 s6=1
# @expect s7=-1235 s8=0xfffffcd2 s9=1232 s10=1234
# @expect a0=0x80000000 a1=1 a2=-1 a3=0x80000001 a4=2 a5=0x08000000 a6=0xf8000000
# @rars yes

    .text
main:
    addi s0, zero, 2047     # largest 12-bit immediate
    addi s1, zero, -2048    # smallest 12-bit immediate
    li   t1, -5
    slti s2, t1, -3         # -5 < -3
    slti s3, t1, -5         # equal is not less
    li   t0, 1234
    sltiu s4, t0, -1        # -1 becomes 0xffffffff: 1234 < 0xffffffff
    li   t2, -1
    sltiu s5, t2, -1        # 0xffffffff < 0xffffffff is false
    sltiu s6, zero, 1       # x < 1 unsigned means x == 0 (seqz)

    xori s7, t0, -1         # xor with all ones is bitwise not
    ori  s8, t0, -2048      # 0x4d2 | 0xfffff800
    andi s9, t0, -16        # clear the low 4 bits: 0x4d0
    andi s10, t0, 0x7ff     # 1234 fits in 11 bits, unchanged

    li   t3, 0x80000001
    slli a0, t3, 31         # bit 0 moves to bit 31
    srli a1, t3, 31         # logical shift: 1
    srai a2, t3, 31         # arithmetic shift: sign bit everywhere
    srai a3, t3, 0          # shift by 0 is a copy
    slli a4, t3, 1          # top bit falls off
    srli a5, t3, 4
    srai a6, t3, 4

    li   a7, 10
    ecall
