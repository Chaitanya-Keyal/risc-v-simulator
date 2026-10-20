# Instruction words of fence, fence.i, fence.tso, unimp, both orders of
# csrw, and the jump and load forms, read back with lw from the (never
# executed) block at `words`. A load from a label stays pc-relative
# (auipc), a load from a number uses x0 or lui.
#
# fence pred, succ puts pred in imm[7:4] and succ in imm[3:0] (bits 27:24
# and 23:20 of the word); each is a number 0..15 (RARS) or some of the
# letters i, o, r, w in that order (GNU, i = 8 ... w = 1). fence alone is
# fence iorw, iorw. fence.tso is fence rw, rw with fm = 1000. unimp is
# csrrw x0, cycle, x0 (see unimp.s).
#
# RARS refuses to read its text segment, and the GNU forms are not RARS
# syntax, hence @rars no. (Run with smc, RARS gives the same words for the
# forms it has: fence 1, 1, fence.i, csrw t0, frm, lw t1, -100, jr/jalr
# t0, -100, b and lw t2, self.)
#
# @expect s0=0x0ff0000f s1=0x0110000f s2=0x0330000f s3=0x0ff0000f
# @expect s4=0x0210000f s5=0x0000000f s6=0x0100000f s7=0x0cf0000f
# @expect s8=0x0850000f s9=0x0000100f s10=0x8330000f s11=0xc0001073
# @expect a0=0x00229073 a1=0x00229073 a2=0xf9c02303 a3=0xf9c28067
# @expect a4=0xf9c280e7 a5=0x00428067 a6=0x004280e7 t1=0x0000006f
# @expect t3=0x00000397 t4=0xffc3a383
# @rars no

    .text
main:
    la   t0, words
    lw   s0, 0(t0)
    lw   s1, 4(t0)
    lw   s2, 8(t0)
    lw   s3, 12(t0)
    lw   s4, 16(t0)
    lw   s5, 20(t0)
    lw   s6, 24(t0)
    lw   s7, 28(t0)
    lw   s8, 32(t0)
    lw   s9, 36(t0)
    lw   s10, 40(t0)
    lw   s11, 44(t0)
    lw   a0, 48(t0)
    lw   a1, 52(t0)
    lw   a2, 56(t0)
    lw   a3, 60(t0)
    lw   a4, 64(t0)
    lw   a5, 68(t0)
    lw   a6, 72(t0)
    lw   t1, 76(t0)
    lw   t3, 80(t0)
    lw   t4, 84(t0)

    li   a7, 10
    ecall

words:
    fence
    fence 1, 1
    fence rw, rw
    fence iorw, iorw
    fence r, w
    fence 0, 0
    fence w, 0
    fence io, 15
    fence 8, ow
    fence.i
    fence.tso
    unimp
    csrw t0, frm            # RARS order
    csrw frm, t0            # GNU order: the same word
    lw   t1, -100           # lw t1, -100(x0)
    jr   t0, -100           # jalr x0, -100(t0)
    jalr t0, -100           # jalr ra, -100(t0)
    jr   4(t0)              # GNU: jalr x0, 4(t0)
    jalr 4(t0)              # GNU: jalr ra, 4(t0)
self:
    b    self               # jal x0, 0
    lw   t2, self           # auipc t2, 0 ; lw t2, -4(t2)
