# An endless loop, for tests/check_cli.py: --max-cycles 242 must stop it
# after exactly 242 clock cycles in either model (the reference ui/'s
# run_batch stops when cycle_count reaches the limit), with status RUNNING
# and "-> stopped: reached max cycle limit (242)". The models stop in
# different places, since a cycle is one instruction only in the
# single-cycle model, so this program is not in the cross-model suite.

    .data
buf:
    .word 0

    .text
main:
    la   s11, buf
    addi s0, zero, 0        # iteration
    addi s1, zero, 100      # dividend, +13 per iteration
    addi s2, zero, 7
    addi s3, zero, 0        # sum of the quotients
    addi t0, zero, 3
    fcvt.s.w fs0, t0        # 3.0
    fmv.w.x fs1, zero       # 0.0, +3.0 per iteration
loop:
    addi s0, s0, 1
    div  t1, s1, s2         # 25 cycles in the pipeline
    addi s1, s1, 13         # independent: finishes first
    add  s3, s3, t1
    mul  t2, s0, s0
    sw   t2, 0(s11)
    lw   s4, 0(s11)
    fadd.s fs1, fs1, fs0
    andi t3, s0, 1
    beqz t3, even           # alternates: mispredicted often
    fdiv.s fs2, fs1, fs0    # odd iterations only
even:
    j    loop
