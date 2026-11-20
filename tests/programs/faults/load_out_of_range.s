# A load from 0x80000000, far outside the 1 MB of memory (0..0xFFFFF):
# MEM_FAULT. The load's destination register is not written and nothing
# after the load runs.
#
# @expect s0=1 t1=0 s1=0
# @expect-status MEM_FAULT
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   t0, 0x80000000
    li   s0, 1
    lw   t1, 0(t0)          # out of range
    li   s1, 2              # never executed
    li   a7, 10
    ecall
