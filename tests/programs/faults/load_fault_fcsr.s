# A faulting load with floating-point instructions right behind it. In the
# pipeline the fdiv.s is in EX, where fcsr is read and written, in the very
# cycle in which the load finds out in MEM that its address is outside
# memory. MEM is evaluated first and a fault there keeps EX from running, so
# the divide by zero never raises DZ and the csrwi behind it never changes
# frm: fcsr ends all zero, as in the single-cycle model, and the load's
# destination is not written.
#
# @expect t2=1 t0=0
# @expect-freg ft4=0x00000000
# @expect-fflags 0x00
# @expect-status MEM_FAULT
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   t2, 1
    fcvt.s.w ft1, t2        # 1.0, exact: no flag
    li   t1, 0x7ffffff0     # far outside the 1 MB of memory
    lw   t0, 0(t1)          # MEM_FAULT
    fdiv.s ft4, ft1, ft2    # 1 / 0 would raise DZ: must not execute
    csrwi frm, 3            # younger still: must not change frm
    li   a7, 10
    ecall
