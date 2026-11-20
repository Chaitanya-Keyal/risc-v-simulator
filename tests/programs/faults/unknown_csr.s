# Only the three floating-point CSRs exist: fflags (0x001), frm (0x002) and
# fcsr (0x003). Any other CSR number makes the instruction illegal, even a
# pure read (csrrs with x0 as its source). Here a csrrw on fflags works, and
# then a read of 0xc02, the retired-instruction counter of machines that
# have one, stops the program.
#
# @expect s0=1 s1=0 t0=0
# @expect-fflags 0x05
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 1
    li   t1, 5
    csrrw s1, fflags, t1    # an implemented CSR: s1 = its old value, 0
    csrrs t0, 0xc02, zero   # no such CSR: illegal, t0 is not written
    li   s0, 2              # never executed
    li   a7, 10
    ecall
