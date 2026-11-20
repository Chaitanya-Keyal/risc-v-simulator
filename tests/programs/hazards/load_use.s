# Loads followed immediately by their consumers (the load-use hazard: the
# value only exists after the memory stage, so a pipeline must stall one
# cycle even with forwarding). Covers: an ALU use, a store of the loaded
# value, a load whose address was just loaded (pointer chasing), a branch
# on a loaded value, and a linked-list walk where every step depends on the
# previous load.
#
# @expect s0=20 s1=10 s2=99 s3=1 s4=150 s5=5 s6=-4

    .data
vals:
    .word 10, 99
ptr:
    .word 0                 # set to &vals[1] at run time
copy:
    .word 0
# linked list: value, next (0 ends the list)
node1:
    .word 10, 0
node2:
    .word 20, 0
node3:
    .word 30, 0
node4:
    .word 40, 0
node5:
    .word 50, 0
neg:
    .byte 0xfc, 0, 0, 0     # -4, and three bytes to fill the word

    .text
main:
    la   t0, vals
    lw   t1, 0(t0)          # 10
    add  s0, t1, t1         # used immediately: 20
    lw   t2, 0(t0)
    sw   t2, 12(t0)         # store the value just loaded (copy)
    lw   s1, 12(t0)         # 10
    addi t3, t0, 4
    sw   t3, 8(t0)          # ptr = &vals[1]
    lw   t4, 8(t0)          # load a pointer ...
    lw   s2, 0(t4)          # ... and use it as an address at once: 99
    lw   t5, 0(t0)
    li   s3, 0
    bne  t5, s1, skip       # branch on a just-loaded value: equal
    li   s3, 1
skip:

    # build the list links at run time: node1 -> node2 -> ... -> node5
    la   t0, node1
    la   t1, node2
    sw   t1, 4(t0)
    la   t0, node3
    sw   t0, 4(t1)
    la   t1, node4
    sw   t1, 4(t0)
    la   t0, node5
    sw   t0, 4(t1)
    la   t0, node1
    li   s4, 0              # sum of values
    li   s5, 0              # node count
walk:
    lw   t1, 0(t0)          # value
    add  s4, s4, t1         # load-use
    addi s5, s5, 1
    lw   t0, 4(t0)          # next pointer ...
    bne  t0, zero, walk     # ... used by the branch immediately

    la   t2, neg
    lb   t3, 0(t2)          # -4
    addi s6, t3, 0          # load-use through a sign-extending load

    li   a7, 10
    ecall
