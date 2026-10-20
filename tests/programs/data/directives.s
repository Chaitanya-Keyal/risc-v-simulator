# Data directives, each read back through its own label:
#   .word / .half / .byte (with char literals) / .float / .dword / .double
#   .ascii (no NUL) followed by .asciz (NUL-terminated) / .string / .space
#   .eqv NAME, value puts the value in place of NAME (see eqv.s)
# Little-endian: the low word of a .dword or .double comes first.
#
# @expect s0=1 s1=-2 s2=0x7fffffff s3=0x1234 s4=-1 s5=65 s6=10 s7=-1 s8=127
# @expect s9=0xbf000000 s10=0x40500000 s11=99
# @expect a0=0 a1=0 a2=0 a3=12 a4=12 a5=0x55667788 a6=0x11223344
# @expect t3=0x3ff00000 t4=0 t5=0x78
# @rars yes

    .eqv SIZE, 12

    .data
words:
    .word 1, -2, 0x7fffffff
dword:
    .dword 0x1122334455667788
dbl:
    .double 1.0
floats:
    .float -0.5, 3.25
halves:
    .half 0x1234, -1
bytes:
    .byte 'A', '\n', -1, 0x7f
chars:
    .ascii "ab"
    .asciz "cd"
str:
    .string "xyz"
zeros:
    .space 8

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
    lbu  s5, 0(t0)          # 'A'
    lbu  s6, 1(t0)          # '\n'
    lb   s7, 2(t0)          # -1
    lb   s8, 3(t0)          # 127
    la   t0, floats
    flw  ft0, 0(t0)
    fmv.x.w s9, ft0         # -0.5
    flw  ft1, 4(t0)
    fmv.x.w s10, ft1        # 3.25
    la   t0, chars
    lbu  s11, 2(t0)         # .asciz continues right after .ascii: 'c'
    lbu  a0, 4(t0)          # the NUL that .asciz added
    la   t0, str
    lbu  a1, 3(t0)          # .string is NUL-terminated too
    la   t0, zeros
    lbu  a2, 5(t0)          # .space is zero-filled (byte loads: not aligned)
    li   a3, SIZE
    addi a4, zero, SIZE
    la   t0, dword
    lw   a5, 0(t0)          # low word first
    lw   a6, 4(t0)
    la   t0, dbl
    lw   t3, 4(t0)          # high word of 1.0 (double)
    lw   t4, 0(t0)
    la   t0, str
    lbu  t5, 0(t0)          # 'x'

    li   a7, 10
    ecall
