# --max-cycles counts clock cycles, not instructions. This program executes
# 67 instructions (the exit ecall is the 67th), but a pipeline needs more
# cycles than that: 4 to fill up, 2 for each mispredicted bne, and with the
# stall unit 2 more per trip, because the bne reads the s1 that the addi
# right before it writes. By hand:
#   forwarding unit, 2-bit predictor: 67 + 4 + 2 x 2 = 75 cycles
#   stall unit, 2-bit predictor: 33 stalls (2 x 15 for the bne, 1 for the
#     first fdiv.s, two behind the fcvt.s.w that makes fs1, and 2 for the
#     ecall behind its addi a7), so 67 + 4 + 33 + 2 x 2 = 108 cycles
# A limit of 1000 cycles is above what any configuration needs, so the
# program must finish under each of them exactly as it does without a limit.
#
# @args --max-cycles 1000
# @expect s0=2 s1=0 t1=2 a7=10
# @expect-freg fs0=2.0 fs1=2.0
# @expect-counters single-cycle cycles=67
# @expect-counters forward/2bit cycles=75 stalls=0 mispredicts=2 retired=67
# @expect-counters stall/2bit cycles=108 stalls=33 mispredicts=2 retired=67

    .text
main:
    lui  s0, 0x10           # 65536
    addi t1, zero, 2
    addi s1, zero, 15       # iterations
    fcvt.s.w fs0, s0        # 65536.0
    fcvt.s.w fs1, t1        # 2.0
loop:
    div  s0, s0, t1         # each divide needs the one before
    fdiv.s fs0, fs0, fs1
    addi s1, s1, -1
    bne  s1, zero, loop
    addi a7, zero, 10
    ecall
