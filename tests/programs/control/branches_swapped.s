# "Greater than" and "less or equal" between two registers. RISC-V only
# has blt, bge, bltu and bgeu, so a > b is written blt b, a and a <= b is
# bge b, a (bltu and bgeu for the unsigned ones): the same instructions as
# in branches_signed.s and branches_unsigned.s, with the operands the other
# way round. Each comparison of t0 with t1 shifts one bit into s0.
#
#   3 > 2 / 2 > 3 / 2 > 2 / 2 <= 2 / 3 <= 2 / -3 <= 2
#   unsigned: -1 > 1 / 1 > -1 / 1 <= -1 / -1 <= 1 / 7 <= 7;  signed: -1 > -2
#   expected bits: 1 0 0 1 0 1 1 0 1 0 1 1
#
# @expect s0=0x96b

    .text
main:
    li   s0, 0
    slli s0, s0, 1
    li   t0, 3
    li   t1, 2
    blt   t1, t0, take1
    j    next1
take1:
    ori  s0, s0, 1
next1:
    slli s0, s0, 1
    li   t0, 2
    li   t1, 3
    blt   t1, t0, take2
    j    next2
take2:
    ori  s0, s0, 1
next2:
    slli s0, s0, 1
    li   t0, 2
    li   t1, 2
    blt   t1, t0, take3
    j    next3
take3:
    ori  s0, s0, 1
next3:
    slli s0, s0, 1
    li   t0, 2
    li   t1, 2
    bge   t1, t0, take4
    j    next4
take4:
    ori  s0, s0, 1
next4:
    slli s0, s0, 1
    li   t0, 3
    li   t1, 2
    bge   t1, t0, take5
    j    next5
take5:
    ori  s0, s0, 1
next5:
    slli s0, s0, 1
    li   t0, -3
    li   t1, 2
    bge   t1, t0, take6
    j    next6
take6:
    ori  s0, s0, 1
next6:
    slli s0, s0, 1
    li   t0, -1
    li   t1, 1
    bltu  t1, t0, take7
    j    next7
take7:
    ori  s0, s0, 1
next7:
    slli s0, s0, 1
    li   t0, 1
    li   t1, -1
    bltu  t1, t0, take8
    j    next8
take8:
    ori  s0, s0, 1
next8:
    slli s0, s0, 1
    li   t0, 1
    li   t1, -1
    bgeu  t1, t0, take9
    j    next9
take9:
    ori  s0, s0, 1
next9:
    slli s0, s0, 1
    li   t0, -1
    li   t1, 1
    bgeu  t1, t0, take10
    j    next10
take10:
    ori  s0, s0, 1
next10:
    slli s0, s0, 1
    li   t0, 7
    li   t1, 7
    bgeu  t1, t0, take11
    j    next11
take11:
    ori  s0, s0, 1
next11:
    slli s0, s0, 1
    li   t0, -1
    li   t1, -2
    blt   t1, t0, take12
    j    next12
take12:
    ori  s0, s0, 1
next12:

    li   a7, 10
    ecall
