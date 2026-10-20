# Handout style: no .data, so the byte below is in the default (text)
# section. "loop:" is still waiting for its address when ".text" comes, and
# it moves with the instruction it labels, past the padding byte, so the
# branch back to it lands on that instruction. With no main, execution
# starts at the first instruction after ".text".
#
# @expect a0=3 s0=2
# @rars no

x:      .byte 1
loop:
        .text
        addi a0, a0, 1
        li   t0, 3
        blt  a0, t0, loop
        li   s0, loop
        addi a7, zero, 10
        ecall
