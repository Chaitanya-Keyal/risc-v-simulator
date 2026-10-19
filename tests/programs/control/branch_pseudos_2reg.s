# Two-register branch pseudo-instructions: bgt ble bgtu bleu swap the
# operands of blt bge bltu bgeu. Each comparison shifts one bit into s0.
#
#   bgt 3,2 / bgt 2,3 / bgt 2,2 / ble 2,2 / ble 3,2 / ble -3,2
#   bgtu -1,1 / bgtu 1,-1 / bleu 1,-1 / bleu -1,1 / bleu 7,7 / bgt -1,-2
#   expected bits: 1 0 0 1 0 1 1 0 1 0 1 1
#
# @expect s0=0x96b
# @rars yes

    .text
main:
    li   s0, 0
    slli s0, s0, 1
    li   t0, 3
    li   t1, 2
    bgt   t0, t1, take1
    j    next1
take1:
    ori  s0, s0, 1
next1:
    slli s0, s0, 1
    li   t0, 2
    li   t1, 3
    bgt   t0, t1, take2
    j    next2
take2:
    ori  s0, s0, 1
next2:
    slli s0, s0, 1
    li   t0, 2
    li   t1, 2
    bgt   t0, t1, take3
    j    next3
take3:
    ori  s0, s0, 1
next3:
    slli s0, s0, 1
    li   t0, 2
    li   t1, 2
    ble   t0, t1, take4
    j    next4
take4:
    ori  s0, s0, 1
next4:
    slli s0, s0, 1
    li   t0, 3
    li   t1, 2
    ble   t0, t1, take5
    j    next5
take5:
    ori  s0, s0, 1
next5:
    slli s0, s0, 1
    li   t0, -3
    li   t1, 2
    ble   t0, t1, take6
    j    next6
take6:
    ori  s0, s0, 1
next6:
    slli s0, s0, 1
    li   t0, -1
    li   t1, 1
    bgtu  t0, t1, take7
    j    next7
take7:
    ori  s0, s0, 1
next7:
    slli s0, s0, 1
    li   t0, 1
    li   t1, -1
    bgtu  t0, t1, take8
    j    next8
take8:
    ori  s0, s0, 1
next8:
    slli s0, s0, 1
    li   t0, 1
    li   t1, -1
    bleu  t0, t1, take9
    j    next9
take9:
    ori  s0, s0, 1
next9:
    slli s0, s0, 1
    li   t0, -1
    li   t1, 1
    bleu  t0, t1, take10
    j    next10
take10:
    ori  s0, s0, 1
next10:
    slli s0, s0, 1
    li   t0, 7
    li   t1, 7
    bleu  t0, t1, take11
    j    next11
take11:
    ori  s0, s0, 1
next11:
    slli s0, s0, 1
    li   t0, -1
    li   t1, -2
    bgt   t0, t1, take12
    j    next12
take12:
    ori  s0, s0, 1
next12:

    li   a7, 10
    ecall
