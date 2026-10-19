# The counter CSRs (cycle, time, instret) are read-only: reading them is
# fine (csrrs with x0), writing them is an illegal instruction.
#
# @expect s0=1 s1=1
# @expect-status ILLEGAL_INSTRUCTION
# @rars no

.text
main:
    li   s0, 1
    csrrs t0, instret, zero # a read: allowed
    snez s1, t0             # some instructions have retired
    li   t1, 5
    csrrw t2, cycle, t1     # a write to a read-only CSR: illegal
    li   s0, 2              # never executed
    li   a7, 10
    ecall
