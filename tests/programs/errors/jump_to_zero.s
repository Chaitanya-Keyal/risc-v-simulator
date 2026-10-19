# Jumping into zero-filled memory: 0x00000000 is not a valid instruction,
# so execution stops with ILLEGAL_INSTRUCTION at the first word.
#
# @expect s0=1
# @expect-status ILLEGAL_INSTRUCTION
# @rars no

.text
main:
    li   s0, 1
    la   t0, blank
    jr   t0                 # into the .space below
    li   s0, 2              # never executed

.data
blank:
    .space 16
