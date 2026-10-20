# A precise store fault with a slow integer unit and a fast divider
# (--latency int=4,div=2, added to every pipeline configuration of the
# runner). The store learns in MEM that its address is out of range; the
# younger fdiv.s (1.0 / 0.0) and mul run in faster units and must still
# not commit: ft4 stays 0, fflags stays 0 (no DZ), a0 stays 0. The older
# fadd.s completes as usual.
#
# @args --latency int=4,div=2
# @expect s0=0x1234 a0=0
# @expect-freg ft0=1.0 ft2=2.0 ft4=0x00000000
# @expect-fflags 0x00
# @expect-status MEM_FAULT
# @rars no

.text
main:
    li   t0, 1
    fcvt.s.w ft0, t0        # 1.0
    fadd.s ft2, ft0, ft0    # older, still in the FP adder: completes
    li   s0, 0x1234
    li   t1, 0x00100000     # one past the end of main memory
    sw   s0, 0(t1)          # MEM_FAULT
    fdiv.s ft4, ft0, ft1    # younger: 1.0 / 0.0 would raise DZ
    mul  a0, s0, s0         # younger: must not commit
    li   a7, 10
    ecall
