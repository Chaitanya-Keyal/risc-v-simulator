# RARS's "value : count" data initialisation: when it is the directive's
# only operand, the value is stored count times (".word 0 : 12" in the
# classic RARS Fibonacci example), with or without blanks around the colon,
# for .word, .half, .byte, .float and .double. A ':' character literal is
# still a character. The sizes are read back as label differences: 16, 48,
# 12, 8, 16, 4, 3, 1 and 2 bytes, in this order. Everything is naturally
# aligned, so RARS (which aligns data) lays it out the same way.
#
# @expect s0=16 s1=0x40040000 s2=48 s3=0x11 s4=12 s5=7 s6=8 s7=0x3fc00000
# @expect s8=16 s9=1 s10=4 s11=-1 a0=3 a1=9 a2=0x3a a3=1 a4=0x3a a5=2
# @rars yes

        .data
dbls:   .double 2.5 : 2
fibs:   .word 0x11 : 12
sevens: .word 7:3
flts:   .float 1.5:2
halves: .half 1 : 8
negh:   .half -1 : 2
bytes:  .byte 9 : 3
colon:  .byte ':'
colons: .byte ':' : 2
endl:

        .text
main:
        la   t0, dbls
        la   t1, fibs
        sub  s0, t1, t0
        lw   s1, 12(t0)         # high word of the second 2.5
        la   t0, sevens
        sub  s2, t0, t1
        lw   s3, 44(t1)         # the twelfth word
        la   t1, flts
        sub  s4, t1, t0
        lw   s5, 8(t0)          # the third 7
        la   t0, halves
        sub  s6, t0, t1
        flw  ft0, 4(t1)         # the second 1.5
        fmv.x.w s7, ft0
        la   t1, negh
        sub  s8, t1, t0
        lhu  s9, 14(t0)         # the eighth half
        la   t0, bytes
        sub  s10, t0, t1
        lh   s11, 2(t1)         # the second -1
        la   t1, colon
        sub  a0, t1, t0
        lbu  a1, 2(t0)          # the third 9
        lbu  a2, 0(t1)          # ':'
        la   t0, colons
        sub  a3, t0, t1
        lbu  a4, 1(t0)          # ':' again
        la   t1, endl
        sub  a5, t1, t0
        li   a7, 10
        ecall
