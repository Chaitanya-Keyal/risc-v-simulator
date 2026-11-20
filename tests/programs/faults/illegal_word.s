# An encoding with no registered instruction (0xffffffff) in the
# instruction stream: the simulator stops with ILLEGAL_INSTRUCTION when it
# reaches it, after the instructions before it have completed and before
# any after it.
#
# @expect s0=5 s1=0
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 5
    .word 0xffffffff        # not an instruction
    li   s1, 6              # never executed
    li   a7, 10
    ecall
