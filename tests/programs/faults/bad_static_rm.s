# The rounding-mode field of an FP instruction may not hold the reserved
# values 5 or 6. 0x003150d3 is fadd.s f1, f2, f3 with rm = 5 (the same
# instruction with rm = rne would be 0x003100d3): ILLEGAL_INSTRUCTION.
# The assembler cannot write that mode, so the word is planted with .word.
#
# @expect s0=1
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 1
    .word 0x003150d3        # fadd.s f1, f2, f3 with rm = 5
    li   s0, 2              # never executed
    li   a7, 10
    ecall
