# A load from 0x80000000, which is neither main memory (0..0xFFFFF, 1 MiB)
# nor the stack segment (0xFFF00000..0xFFFFFFFF): MEM_FAULT. The load's
# destination register is not written.
#
# @expect s0=1 t1=0 s1=0
# @expect-status MEM_FAULT
# @rars no

.text
main:
    li   t0, 0x80000000
    li   s0, 1
    lw   t1, 0(t0)          # out of range
    li   s1, 2              # never executed
    li   a7, 10
    ecall
