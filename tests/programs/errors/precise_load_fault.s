# A precise load fault while the integer unit is the slowest one
# (--latency int=10, added to every pipeline configuration of the runner).
# The load learns in MEM, ten cycles after entering EX, that its address
# is not mapped. The younger mul, fcvt.s.w and fdiv.s run in faster units,
# so they would finish first and commit before the fault if ID let them
# issue. Nothing after the load may change the state: a0, a1, ft1 and ft4
# stay 0, no flag is raised and no FP instruction retires.
#
# @args --latency int=10
# @expect t2=6 t0=0 a0=0 a1=0
# @expect-freg ft1=0x00000000 ft4=0x00000000
# @expect-fflags 0x00
# @expect-status MEM_FAULT
# @rars no

.text
main:
    li   t2, 6
    li   t1, 0x7ffffff0     # neither main memory nor the stack segment
    lw   t0, 0(t1)          # MEM_FAULT
    mul  a0, t2, t2         # younger: must not commit
    fcvt.s.w ft1, t2        # younger: must not commit
    fdiv.s ft4, ft1, ft2    # 6 / 0: would raise DZ
    addi a1, zero, 1        # younger: must not commit
    li   a7, 10
    ecall
