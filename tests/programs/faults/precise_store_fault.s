# A precise store fault. The store learns in MEM that its address is one
# past the end of memory. The fdiv.s (1.0 / 0.0) and the mul behind it must
# not take effect: ft4 stays 0, fflags stays 0 (no DZ) and a0 stays 0. The
# fadd.s before the store completes as usual.
#
# @expect s0=0x1234 a0=0
# @expect-freg ft0=1.0 ft2=2.0 ft4=0x00000000
# @expect-fflags 0x00
# @expect-status MEM_FAULT
# RARS reports a fault as a runtime exception of its own, not as a status.
# @rars no

.text
main:
    li   t0, 1
    fcvt.s.w ft0, t0        # 1.0
    fadd.s ft2, ft0, ft0    # older: completes
    li   s0, 0x1234
    li   t1, 0x00100000     # one past the end of memory
    sw   s0, 0(t1)          # MEM_FAULT
    fdiv.s ft4, ft0, ft1    # younger: 1.0 / 0.0 would raise DZ
    mul  a0, s0, s0         # younger: must not commit
    li   a7, 10
    ecall
