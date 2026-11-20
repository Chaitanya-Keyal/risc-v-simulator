# Memory is 1 MB: its last word (0xFFFFC) is usable, a store at 0x100000,
# one past the end, is a MEM_FAULT and nothing after it runs.
#
# @expect s0=0x1234 s1=0
# @expect-status MEM_FAULT
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   t0, 0x000ffffc     # the last word of memory
    li   t1, 0x1234
    sw   t1, 0(t0)
    lw   s0, 0(t0)
    li   t2, 0x00100000     # one past the end
    sw   t1, 0(t2)          # out of range
    li   s1, 5              # never executed
    li   a7, 10
    ecall
