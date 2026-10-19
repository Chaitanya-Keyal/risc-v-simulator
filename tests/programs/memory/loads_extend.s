# Loads of every width: lb and lh sign-extend, lbu and lhu zero-extend, and
# memory is little-endian (the lowest address holds the least significant
# byte of a word).
#
# @expect s0=-128 s1=0x80 s2=0x7f s3=-1 s4=255
# @expect s5=0xffff8000 s6=0x8000 s7=0x7fff s8=0x80000000
# @expect a0=0x44 a1=0x11 a2=0x1122 a3=0x3344 a4=0x11223344
# @rars yes

    .data
bytes:
    .byte 0x80, 0x7f, 0xff, 0x01
halves:
    .half 0x8000, 0x7fff
words:
    .word 0x80000000, 0x11223344

    .text
main:
    la   t0, bytes
    lb   s0, 0(t0)          # 0x80 sign-extends to -128
    lbu  s1, 0(t0)          # 0x80 zero-extends to 128
    lb   s2, 1(t0)          # 0x7f is positive either way
    lb   s3, 2(t0)          # 0xff is -1 signed
    lbu  s4, 2(t0)          # ... and 255 unsigned

    la   t1, halves
    lh   s5, 0(t1)          # 0x8000 sign-extends
    lhu  s6, 0(t1)
    lh   s7, 2(t1)          # 0x7fff is positive

    la   t2, words
    lw   s8, 0(t2)
    lbu  a0, 4(t2)          # lowest byte of 0x11223344
    lbu  a1, 7(t2)          # highest byte
    lhu  a2, 6(t2)          # upper half
    lhu  a3, 4(t2)          # lower half
    lw   a4, 4(t2)

    li   a7, 10
    ecall
