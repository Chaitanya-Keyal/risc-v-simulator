# --max-cycles limits instructions, not clock cycles, so a program gets the
# same budget in every model. This one runs 67 instructions, the exit ecall
# being the 67th, but its chain of dependent divides (integer and FP, on
# the one unpipelined divider) keeps the pipeline busy for about 760 cycles
# (75 with 1-cycle units, 67 in the single-cycle model). With
# --max-cycles 67 it must finish in every configuration; one instruction
# less would stop it at the ecall, as a RARS step limit of 66 does.
#
# @args --max-cycles 67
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
