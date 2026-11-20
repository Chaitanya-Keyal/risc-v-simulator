# Every pseudo-instruction and alias of the course assembler assembles to
# the same words as the real instruction(s) it stands for. The block
# `short` holds one of each form, the block `real` the instructions they
# stand for, in the same order; the program compares the two word by word.
# Neither block is ever executed.
#   s0      the OR of all the differences: 0
#   s1      words compared: 36
#   s2, s3  the sizes of the two blocks: 144 bytes each, so every li and la
#           is two words, also for a constant that would fit one addi
#   s4, s5, s6  nop, ret and a j to itself against the RISC-V encodings of
#           addi x0, x0, 0 (0x00000013), jalr x0, 0(x1) (0x00008067) and
#           jal x0, 0 (0x0000006f)
#
# @expect s0=0 s1=36 s2=144 s3=144 s4=0x00000013 s5=0x00008067 s6=0x0000006f
# RARS does not let a program read its own code, and lacks some of the aliases.
# @rars no

    .text
main:
    la   t0, short
    la   t1, real
    la   t2, real_end
    sub  s2, t1, t0         # size of `short`
    sub  s3, t2, t1         # size of `real`
    li   s0, 0
    li   s1, 0
compare:
    lw   t3, 0(t0)
    lw   t4, 0(t1)
    xor  t5, t3, t4
    or   s0, s0, t5
    addi s1, s1, 1
    addi t0, t0, 4
    addi t1, t1, 4
    bne  t1, t2, compare

    la   t0, short
    lw   s4, 0(t0)          # nop
    lw   s5, 4(t0)          # ret
    la   t0, self
    lw   s6, 0(t0)          # j self

    li   a7, 10
    ecall

self:
    j    self               # never reached: only its word is read

short:
    nop
    ret
    mv   t0, t1
    li   t0, 0x12345678
    li   t0, 5              # would fit one addi: still lui + addi
    li   t0, 0x800          # bit 11 set: the lui part is one larger
    li   t0, -1
    la   t0, short          # la is li with a label
    fmv.s   ft0, ft1
    fneg.s  ft0, ft1
    fabs.s  ft0, ft1
    frcsr   t0
    frrm    t0
    frflags t0
    fscsr   t1
    fscsr   t0, t1
    fsrm    t1
    fsrm    t0, t1
    fsflags t1
    fsflags t0, t1
    fsrmi   3
    fsrmi   t0, 3
    fsflagsi 3
    fsflagsi t0, 3
    csrr    t0, fcsr
    csrw    fcsr, t1
    csrs    fflags, t1
    csrc    fflags, t1
    csrwi   frm, 5
    csrsi   fflags, 1
    csrci   fcsr, 1
real:
    addi zero, zero, 0
    jalr zero, 0(ra)
    addi t0, t1, 0
    lui  t0, 0x12345
    addi t0, t0, 0x678
    lui  t0, 0
    addi t0, t0, 5
    lui  t0, 1
    addi t0, t0, -2048
    lui  t0, 0
    addi t0, t0, -1
    li   t0, short
    fsgnj.s  ft0, ft1, ft1
    fsgnjn.s ft0, ft1, ft1
    fsgnjx.s ft0, ft1, ft1
    csrrs  t0, fcsr, zero
    csrrs  t0, frm, zero
    csrrs  t0, fflags, zero
    csrrw  zero, fcsr, t1
    csrrw  t0, fcsr, t1
    csrrw  zero, frm, t1
    csrrw  t0, frm, t1
    csrrw  zero, fflags, t1
    csrrw  t0, fflags, t1
    csrrwi zero, frm, 3
    csrrwi t0, frm, 3
    csrrwi zero, fflags, 3
    csrrwi t0, fflags, 3
    csrrs  t0, fcsr, zero
    csrrw  zero, fcsr, t1
    csrrs  zero, fflags, t1
    csrrc  zero, fflags, t1
    csrrwi zero, frm, 5
    csrrsi zero, fflags, 1
    csrrci zero, fcsr, 1
real_end:
