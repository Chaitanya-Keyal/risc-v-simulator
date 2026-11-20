# A precise load fault. The load learns in MEM that its address is outside
# memory, with the mul behind it in EX and the FP instructions in ID and IF.
# Nothing after the load may change the state: a0, a1, ft1 and ft4 stay 0
# and no flag is raised (the fdiv.s by zero would set DZ).
#
# @expect t2=6 t0=0 a0=0 a1=0
# @expect-freg ft1=0x00000000 ft4=0x00000000
# @expect-fflags 0x00
# @expect-status MEM_FAULT
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   t2, 6
    li   t1, 0x7ffffff0     # far outside the 1 MB of memory
    lw   t0, 0(t1)          # MEM_FAULT
    mul  a0, t2, t2         # younger: must not commit
    fcvt.s.w ft1, t2        # younger: must not commit
    fdiv.s ft4, ft1, ft2    # 6 / 0: would raise DZ
    addi a1, zero, 1        # younger: must not commit
    li   a7, 10
    ecall
