# A precise CSR fault. A write to CSR 0xc00 is an illegal instruction: no
# such CSR exists (only fflags, frm and fcsr do). The pipeline finds that
# out in EX, while the fadd.s behind it is still in ID. Nothing after the
# csrw may change the state: ft1 stays 0 and no flag is raised.
#
# @expect t0=1
# @expect-freg ft0=0x3f800000 ft1=0x00000000
# @expect-fflags 0x00
# @expect-status ILLEGAL_INSTRUCTION
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   t0, 1
    fcvt.s.w ft0, t0
    csrw 0xc00, t0          # ILLEGAL_INSTRUCTION: no such CSR
    fadd.s ft1, ft0, ft0    # younger: must not commit
    li   a7, 10
    ecall
