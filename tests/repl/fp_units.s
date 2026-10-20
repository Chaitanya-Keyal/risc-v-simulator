# Debugger scenario (tests/check_repl.py breaks at 0x20, 0x28 and 0x34).
# The FP units finish out of order: fdiv.s takes 25 cycles, fmul.s 7,
# fadd.s 4. At 0x20 the fdiv.s (1/3, inexact) has completed and fflags is
# NX only: the overflowing fadd.s at the breakpoint must not have run. At
# 0x28 ft4 = inf and fflags = OF NX. At 0x34 the fsqrt.s and the fmul.s
# that needs the divide have completed.

    .text
main:
    addi t0, zero, 1        # 0x00
    fcvt.s.w ft0, t0        # 0x04  1.0
    addi t0, zero, 3        # 0x08
    fcvt.s.w ft1, t0        # 0x0c  3.0
    lui  t0, 0x7f800        # 0x10
    addi t0, t0, -1         # 0x14  0x7f7fffff
    fmv.w.x ft2, t0         # 0x18  the largest float
    fdiv.s ft3, ft0, ft1    # 0x1c  1/3: NX, 25 cycles
    fadd.s ft4, ft2, ft2    # 0x20  overflow: OF NX
    fmul.s ft5, ft1, ft1    # 0x24  9.0
    addi t1, zero, 5        # 0x28
    fsqrt.s ft6, ft5        # 0x2c  3.0
    fmul.s ft7, ft3, ft1    # 0x30  needs the divide
    addi t2, zero, 6        # 0x34
    addi a7, zero, 10       # 0x38
    ecall                   # 0x3c
