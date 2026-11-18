# Every kind of pipeline hazard in one program. Run it with
#   ./rvsim docs/examples/hazards.s --batch --trace
# (the defaults: forward, 2bit; the trace shows the address in each
# stage, --diagram or the debugger's step shows why one waits) and
# compare with --pipeline (lab sheet 2's 3-latch stalling, no prediction).
# By default every EX unit takes 1 cycle (lab sheet 5); add --latency hp
# for Hennessy & Patterson's multi-cycle FP units, which the cycle counts
# in the comments below assume.
#
# @expect t1=7 t2=14 t3=15 t4=0
# @expect-freg ft0=14.0 ft1=15.0 ft2=0x3f6eeeef ft3=0x3feeeeef
# @expect-fflags 0x01
.data
val: .word 7

.text
main:
    la   t0, val
    lw   t1, 0(t0)        # load ...
    add  t2, t1, t1       # ... used at once: load-use stall
    addi t3, t2, 1        # RAW on t2: forwarded from EX/MEM
    addi t4, zero, 3
loop:
    addi t4, t4, -1
    bnez t4, loop         # control hazard: mispredicted on entry and exit
    fcvt.s.w ft0, t2      # fpadd unit (4 cycles with --latency hp)
    fcvt.s.w ft1, t3
    fdiv.s ft2, ft0, ft1  # needs both conversions; div unit (25 with hp)
    fadd.s ft3, ft2, ft2  # RAW on the divide: forwarded, or waits with hp
    addi a7, zero, 10
    ecall                 # waits until the older units are empty (hp)
