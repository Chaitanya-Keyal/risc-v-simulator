# Jumping into zero-filled memory: 0x00000000 is not a valid instruction,
# so execution stops with ILLEGAL_INSTRUCTION at the first word of `blank`.
# In the pipeline the jalr redirects from EX; the li behind it, fetched
# already, is squashed and never executes.
#
# @expect s0=1
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 1
    la   t0, blank
    jalr zero, 0(t0)        # into the zero words below
    li   s0, 2              # never executed

.data
blank:
    .word 0, 0, 0, 0
