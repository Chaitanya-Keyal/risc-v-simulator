# Branches that compare a register with x0, in either operand position:
# the six tests against zero, each with a taken and a not-taken case.
# RISC-V has no instruction for "less or equal" and "greater", so those
# put x0 first: t0 <= 0 is bge zero, t0 and t0 > 0 is blt zero, t0. Each
# comparison shifts one bit into s0 (1 = taken), first comparison in the
# highest bit.
#
#   0 == 0 / 4 == 0 / 4 != 0 / 0 != 0 / 0 <= 0 / 1 <= 0 / -1 <= 0
#   0 >= 0 / -1 >= 0 / -1 < 0 / 0 < 0 / 1 > 0 / 0 > 0 / MIN > 0
#   expected bits: 1 0 1 0 1 0 1 1 0 1 0 1 0 0
#
# @expect s0=0x2ad4

    .text
main:
    li   s0, 0
    slli s0, s0, 1
    li   t0, 0
    beq   t0, zero, take1
    j    next1
take1:
    ori  s0, s0, 1
next1:
    slli s0, s0, 1
    li   t0, 4
    beq   t0, zero, take2
    j    next2
take2:
    ori  s0, s0, 1
next2:
    slli s0, s0, 1
    li   t0, 4
    bne   t0, zero, take3
    j    next3
take3:
    ori  s0, s0, 1
next3:
    slli s0, s0, 1
    li   t0, 0
    bne   t0, zero, take4
    j    next4
take4:
    ori  s0, s0, 1
next4:
    slli s0, s0, 1
    li   t0, 0
    bge   zero, t0, take5
    j    next5
take5:
    ori  s0, s0, 1
next5:
    slli s0, s0, 1
    li   t0, 1
    bge   zero, t0, take6
    j    next6
take6:
    ori  s0, s0, 1
next6:
    slli s0, s0, 1
    li   t0, -1
    bge   zero, t0, take7
    j    next7
take7:
    ori  s0, s0, 1
next7:
    slli s0, s0, 1
    li   t0, 0
    bge   t0, zero, take8
    j    next8
take8:
    ori  s0, s0, 1
next8:
    slli s0, s0, 1
    li   t0, -1
    bge   t0, zero, take9
    j    next9
take9:
    ori  s0, s0, 1
next9:
    slli s0, s0, 1
    li   t0, -1
    blt   t0, zero, take10
    j    next10
take10:
    ori  s0, s0, 1
next10:
    slli s0, s0, 1
    li   t0, 0
    blt   t0, zero, take11
    j    next11
take11:
    ori  s0, s0, 1
next11:
    slli s0, s0, 1
    li   t0, 1
    blt   zero, t0, take12
    j    next12
take12:
    ori  s0, s0, 1
next12:
    slli s0, s0, 1
    li   t0, 0
    blt   zero, t0, take13
    j    next13
take13:
    ori  s0, s0, 1
next13:
    slli s0, s0, 1
    li   t0, 0x80000000
    blt   zero, t0, take14
    j    next14
take14:
    ori  s0, s0, 1
next14:

    li   a7, 10
    ecall
