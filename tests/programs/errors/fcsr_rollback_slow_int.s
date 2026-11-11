# The same with a 4-cycle integer unit (--latency int=4 on every pipeline
# configuration): the load is still in EX while the fdiv.s and the csrwi
# behind it run their EX work, so the fault has two younger fcsr changes to
# undo. fcsr is written in EX (lab sheet 5), so when the load faults in MEM the
# fdiv.s right behind it has already raised DZ in EX. The fault must undo
# that: fcsr ends as the single-cycle model leaves it, all zero.
#
# @expect t2=1 t0=0
# @expect-freg ft4=0x00000000
# @expect-fflags 0x00
# @expect-status MEM_FAULT
# @args --latency int=4
# @rars no

.text
main:
    li   t2, 1
    fcvt.s.w ft1, t2        # 1.0, exact: no flag
    li   t1, 0x7ffffff0     # neither main memory nor the stack segment
    lw   t0, 0(t1)          # MEM_FAULT
    fdiv.s ft4, ft1, ft2    # 1 / 0: DZ, raised in EX, must be undone
    csrwi frm, 3            # younger still: must not change frm
    li   a7, 10
    ecall
