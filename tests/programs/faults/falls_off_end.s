# A program without an exit: after its last instruction execution runs
# into the zero-filled memory that follows, and 0x00000000 is not an
# instruction: ILLEGAL_INSTRUCTION, with the registers as the last real
# instruction left them.
#
# @expect s0=3
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 1
    addi s0, s0, 2
