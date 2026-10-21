# A precise fault. The load faults while an older square root is still in
# the 25-cycle divide unit, and younger instructions are already in the
# pipeline. The final state must be exactly that of the single-cycle model:
# the fsqrt completes (ft1 = 3.0), the instructions after the load never
# do (t3 = 0), and pc points at the load.
#   ./rvsim docs/examples/precise_fault.s --pipeline --hazard forwarding --bp 2bit --trace
#
# @expect t0=9 t1=0x80000000 t2=0 t3=0
# @expect-freg ft1=3.0
# @expect-status MEM_FAULT
.text
main:
    li   t0, 9
    fcvt.s.w ft0, t0
    fsqrt.s ft1, ft0      # div unit, 25 cycles
    li   t1, 0x80000000   # not mapped
    lw   t2, 0(t1)        # MEM_FAULT
    addi t3, zero, 1      # younger: squashed
    li   a7, 10
    ecall
