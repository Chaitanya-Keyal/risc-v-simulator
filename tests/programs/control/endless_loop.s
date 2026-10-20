# An endless loop, stopped by --max-cycles 242. The limit is a number of
# instructions in every model: the single-cycle model runs one per cycle,
# the pipeline issues 242 and stops once they have all committed. So every
# configuration stops in the same state (registers, memory, pc = the next
# instruction, status RUNNING), not wherever its clock happened to be.
#
# 9 setup instructions, then iterations of 12 (odd: with the fdiv.s) and
# 11 instructions: 20 iterations end at instruction 239, and instruction
# 242 is the addi right after the 21st iteration's divide. In the pipeline
# that addi finishes long before the 25-cycle divide, and the add after it
# must not run: s1 has its new value, t1 the quotient, s3 the sum of the
# first 20 quotients only, and the pc points at the add.
#
# @args --max-cycles 242
# @expect-status RUNNING
# @expect s0=21 s1=373 t1=51 s3=630 t2=400 s4=400 t3=0
# @expect-freg fs0=3.0 fs1=60.0 fs2=19.0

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
