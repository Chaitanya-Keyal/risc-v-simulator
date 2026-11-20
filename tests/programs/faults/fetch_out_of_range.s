# A jump to 0x00100000, the first address past the 1 MB of memory: the
# fetch there is a MEM_FAULT. The instructions before the jump complete;
# the li behind it, which the pipeline has fetched already, never executes.
#
# @expect s0=1 s1=0 t0=0x00100000
# @expect-status MEM_FAULT
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   s0, 1
    li   t0, 0x00100000     # one past the end of memory
    jalr zero, 0(t0)        # the jump itself is legal
    li   s1, 2              # never executed
    li   a7, 10
    ecall
