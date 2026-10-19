# A program without an exit: after its last instruction execution runs
# into the zero-filled memory that follows and stops with
# ILLEGAL_INSTRUCTION (RARS would report "dropped off the bottom").
#
# @expect s0=3
# @expect-status ILLEGAL_INSTRUCTION
# @rars no

.text
main:
    li   s0, 1
    addi s0, s0, 2
