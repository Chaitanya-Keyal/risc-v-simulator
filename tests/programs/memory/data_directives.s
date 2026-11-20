# The data directives, each read back through its own label: .word, .half,
# .byte and .float, with several values on a line, negative values and hex.
# Values are stored little-endian in source order, and nothing is padded:
# the blocks below are sized so that every label is naturally aligned
# anyway.
#
# @expect s0=1 s1=-2 s2=0x7fffffff s3=0x1234 s4=-1 s5=65 s6=10 s7=-1 s8=127
# @expect s9=0xbf000000 s10=0x40500000

    .data
words:
    .word 1, -2, 0x7fffffff
floats:
    .float -0.5, 3.25
halves:
    .half 0x1234, -1
bytes:
    .byte 65, 10, -1, 0x7f

    .text
main:
    la   t0, words
    lw   s0, 0(t0)
    lw   s1, 4(t0)
    lw   s2, 8(t0)
    la   t0, halves
    lhu  s3, 0(t0)
    lh   s4, 2(t0)
    la   t0, bytes
    lbu  s5, 0(t0)          # 65 is 'A'
    lbu  s6, 1(t0)          # 10 is a newline
    lb   s7, 2(t0)          # -1
    lb   s8, 3(t0)          # 127
    la   t0, floats
    flw  ft0, 0(t0)
    fmv.x.w s9, ft0         # -0.5
    flw  ft1, 4(t0)
    fmv.x.w s10, ft1        # 3.25

    li   a7, 10
    ecall
