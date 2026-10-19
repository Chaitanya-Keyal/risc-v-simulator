# Compare-with-zero branch pseudo-instructions: beqz bnez blez bgez bltz
# bgtz, each with a taken and a not-taken case. Each comparison shifts one
# bit into s0 (1 = taken), first comparison in the highest bit.
#
#   beqz 0 / beqz 4 / bnez 4 / bnez 0 / blez 0 / blez 1 / blez -1
#   bgez 0 / bgez -1 / bltz -1 / bltz 0 / bgtz 1 / bgtz 0 / bgtz MIN
#   expected bits: 1 0 1 0 1 0 1 1 0 1 0 1 0 0
#
# @expect s0=0x2ad4
# @rars yes

    .text
main:
    li   s0, 0
    slli s0, s0, 1
    li   t0, 0
    beqz  t0, take1
    j    next1
take1:
    ori  s0, s0, 1
next1:
    slli s0, s0, 1
    li   t0, 4
    beqz  t0, take2
    j    next2
take2:
    ori  s0, s0, 1
next2:
    slli s0, s0, 1
    li   t0, 4
    bnez  t0, take3
    j    next3
take3:
    ori  s0, s0, 1
next3:
    slli s0, s0, 1
    li   t0, 0
    bnez  t0, take4
    j    next4
take4:
    ori  s0, s0, 1
next4:
    slli s0, s0, 1
    li   t0, 0
    blez  t0, take5
    j    next5
take5:
    ori  s0, s0, 1
next5:
    slli s0, s0, 1
    li   t0, 1
    blez  t0, take6
    j    next6
take6:
    ori  s0, s0, 1
next6:
    slli s0, s0, 1
    li   t0, -1
    blez  t0, take7
    j    next7
take7:
    ori  s0, s0, 1
next7:
    slli s0, s0, 1
    li   t0, 0
    bgez  t0, take8
    j    next8
take8:
    ori  s0, s0, 1
next8:
    slli s0, s0, 1
    li   t0, -1
    bgez  t0, take9
    j    next9
take9:
    ori  s0, s0, 1
next9:
    slli s0, s0, 1
    li   t0, -1
    bltz  t0, take10
    j    next10
take10:
    ori  s0, s0, 1
next10:
    slli s0, s0, 1
    li   t0, 0
    bltz  t0, take11
    j    next11
take11:
    ori  s0, s0, 1
next11:
    slli s0, s0, 1
    li   t0, 1
    bgtz  t0, take12
    j    next12
take12:
    ori  s0, s0, 1
next12:
    slli s0, s0, 1
    li   t0, 0
    bgtz  t0, take13
    j    next13
take13:
    ori  s0, s0, 1
next13:
    slli s0, s0, 1
    li   t0, 0x80000000
    bgtz  t0, take14
    j    next14
take14:
    ori  s0, s0, 1
next14:

    li   a7, 10
    ecall
