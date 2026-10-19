# frm can hold the reserved rounding modes 5-7, but an FP instruction with
# the dynamic rounding mode (rm = dyn, the default) is then an illegal
# instruction. Instructions before it complete.
#
# @expect s0=1 s1=5
# @expect-status ILLEGAL_INSTRUCTION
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
