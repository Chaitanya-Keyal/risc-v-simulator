# Integer pseudo-instructions from the RARS table:
#   sgt rd, rs, rt  = slt rd, rt, rs        sgtu = sltu, sources swapped
#   sext.b rd, rs   = slli rd, rs, 24 ; srai rd, rd, 24   (sext.h: 16)
#   zext.b rd, rs   = andi rd, rs, 255
#   zext.h rd, rs   = slli rd, rs, 16 ; srli rd, rd, 16
#   b label         = jal x0, label
#   jalr rs, imm    = jalr ra, rs, imm      jr rs, imm = jalr x0, rs, imm
#
# t0 = 5, t1 = -3 (0xfffffffd unsigned), t2 = 0x1234ab85, t3 = 0x7f7f
#
# @expect s0=1 s1=0 s2=0 s3=1 s4=0 s5=0
# @expect a0=0xffffff85 a1=0xffffab85 a2=0x85 a3=0xab85
# @expect a4=0x7f a5=0x7f7f a6=0xffffff80 t4=0x7f7f
# @expect s6=1 s7=1 s8=7 s9=5
# @rars yes

    .text
main:
    li     t0, 5
    li     t1, -3
    sgt    s0, t0, t1       # 5 > -3
    sgt    s1, t1, t0       # -3 > 5 is false
    sgtu   s2, t0, t1       # 5 > 0xfffffffd unsigned is false
    sgtu   s3, t1, t0
    sgt    s4, t0, t0       # equal: false
    sgtu   s5, zero, zero

    li     t2, 0x1234ab85
    sext.b a0, t2
    sext.h a1, t2
    zext.b a2, t2
    zext.h a3, t2
    li     t3, 0x7f7f
    sext.b a4, t3           # positive byte and half stay as they are
    sext.h a5, t3
    li     a6, 0x80
    sext.b a6, a6           # rd == rs
    li     t4, 0xffff7f7f
    zext.h t4, t4

    li     s6, 1
    b      over             # unconditional
    li     s6, 99
over:
    li     s7, 0
    la     t5, add100
    jalr   t5, 4            # calls add100 + 4 (skips the +100), links ra
    li     s8, 0
    la     t5, landing
    jr     t5, 4            # jumps past the first instruction of landing
    j      done
landing:
    addi   s8, zero, 99     # skipped
    addi   s8, zero, 7
    la     t5, past
    jr     t5, -4           # a negative offset: the instruction before past
    addi   s9, zero, 99     # skipped
    addi   s9, zero, 5
past:
done:
    li     a7, 10
    ecall

add100:
    addi   s7, s7, 100
    addi   s7, s7, 1
    ret
