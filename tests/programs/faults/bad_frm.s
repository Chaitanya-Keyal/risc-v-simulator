# frm can hold the reserved rounding modes 5 to 7 (the CSR stores any three
# bits), but an FP instruction that takes its rounding mode from frm (rm =
# dyn, which the assembler encodes when no mode is written) is then an
# illegal instruction. The instructions before it complete, nothing after
# it runs.
#
# @expect s0=1 s1=5
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 1
    li   t0, 5
    fsrm t0                 # storing a reserved mode is allowed
    frrm s1
    fadd.s ft0, ft1, ft2    # dyn rounding with frm = 5: illegal
    li   s0, 2              # never executed
    li   a7, 10
    ecall
