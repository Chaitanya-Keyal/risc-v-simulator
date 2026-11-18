# --max-cycles counts clock cycles, as in the handout and the reference ui/
# (its run_batch stops when cycle_count reaches the limit). This program
# runs 67 instructions, the exit ecall being the 67th, but its chain of
# dependent divides (integer and FP, on the one unpipelined divider) keeps
# the pipeline busy: 67 cycles single-cycle, 75 with the default 1-cycle
# units, 760 with --latency hp. A limit of 1000 cycles lets it finish in
# every configuration (tests/check_cli.py checks a limit that stops it).
#
# @args --max-cycles 1000
# @expect s0=2 s1=0 t1=2 a7=10
# @expect-freg fs0=2.0 fs1=2.0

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
    bnez s1, loop
    addi a7, zero, 10
    ecall
