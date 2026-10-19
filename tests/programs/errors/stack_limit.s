# The stack segment. sp starts at 0 in this simulator, so the first push
# wraps to 0xFFFFFFF0, inside the stack segment 0xFFF00000..0xFFFFFFFF
# (1 MiB at the top of the address space). Its lowest word works; the
# word just below it is out of range (MEM_FAULT).
#
# @expect s0=0 s1=0xfffffff0 s2=77 s3=88 s4=0
# @expect-status MEM_FAULT
# @rars no

.text
main:
    mv   s0, sp             # 0
    addi sp, sp, -16        # 0xfffffff0
    mv   s1, sp
    li   t0, 77
    sw   t0, 12(sp)
    lw   s2, 12(sp)
    li   t1, 0xfff00000     # lowest address of the stack segment
    li   t2, 88
    sw   t2, 0(t1)
    lw   s3, 0(t1)
    li   t3, 0xffeffffc     # just below the segment
    sw   t2, 0(t3)          # out of range
    li   s4, 1              # never executed
    li   a7, 10
    ecall
