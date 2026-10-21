# Hazards that only exist because functional units have different
# latencies. Run it with:
#   ./rvsim docs/examples/waw_structural.s --pipeline --hazard forwarding --bp 2bit --trace
#
# @expect-freg ft2=14.0 ft3=1.0 ft4=40.0 ft5=16.0
.text
main:
    li   t0, 10
    fcvt.s.w ft0, t0      # 10.0
    li   t0, 4
    fcvt.s.w ft1, t0      # 4.0
    fdiv.s ft2, ft0, ft1  # 2.5, div unit (25 cycles, not pipelined)
    fadd.s ft2, ft0, ft1  # WAW: must not finish before the fdiv above
    fdiv.s ft3, ft0, ft0  # structural: the divider is still busy
    fmul.s ft4, ft0, ft1  # mul unit (7 cycles, pipelined) ...
    fmul.s ft5, ft1, ft1  # ... accepts a new multiply every cycle
    li   a7, 10
    ecall
