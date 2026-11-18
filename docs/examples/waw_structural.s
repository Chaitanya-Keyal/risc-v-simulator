# Hazards that only exist because functional units have different
# latencies, so they need Hennessy & Patterson's multi-cycle units (with
# the default 1-cycle units of lab sheet 5 nothing stalls). Run it with:
#   ./rvsim docs/examples/waw_structural.s --batch --latency hp --trace
# (the defaults: forward, 2bit; the debugger's step shows what is in
# each unit)
#
# @expect-freg ft2=14.0 ft3=1.0 ft4=40.0 ft5=16.0
# @args --latency hp
.text
main:
    addi t0, zero, 10
    fcvt.s.w ft0, t0      # 10.0
    addi t0, zero, 4
    fcvt.s.w ft1, t0      # 4.0
    fdiv.s ft2, ft0, ft1  # 2.5, div unit (25 cycles with hp, not pipelined)
    fadd.s ft2, ft0, ft1  # WAW: must not finish before the fdiv above
    fdiv.s ft3, ft0, ft0  # structural: the divider is still busy
    fmul.s ft4, ft0, ft1  # mul unit (7 cycles with hp, pipelined) ...
    fmul.s ft5, ft1, ft1  # ... accepts a new multiply every cycle
    addi a7, zero, 10
    ecall
