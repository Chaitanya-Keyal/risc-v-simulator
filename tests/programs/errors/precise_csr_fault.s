# A precise CSR fault while the integer unit is the slowest one
# (--latency int=10 on every pipeline configuration). Writing the read-only
# cycle counter is illegal; the CSR instruction finds out in EX, but it is
# in the 10-cycle unit, so the younger fadd.s (1 cycle) would finish and
# commit first if ID let it issue. Nothing after the csrw may change the
# state: ft1 stays 0 and no flag is raised.
#
# @args --latency int=10
# @expect t0=1
# @expect-freg ft0=0x3f800000 ft1=0x00000000
# @expect-fflags 0x00
# @expect-status ILLEGAL_INSTRUCTION
# @rars no

.text
main:
    li   t0, 1
    fcvt.s.w ft0, t0
    csrw cycle, t0          # ILLEGAL_INSTRUCTION: cycle is read-only
    fadd.s ft1, ft0, ft0    # younger: must not commit
    li   a7, 10
    ecall
