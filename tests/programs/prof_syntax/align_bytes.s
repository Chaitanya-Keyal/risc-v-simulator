# The handout assembler's `.align n` pads to the next multiple of n BYTES
# (RARS and GNU as instead align to 2^n, which is why this is @rars no).
# Code is 0x34 bytes, so the data starts at 0x34:
#   0x34 b1: 1 2 3   .align 4 -> 0x38
#   0x38 w1: 0x11111111, 0x3c: 9   .align 8 -> 0x40
#   0x40 w2: 0x22222222, 0x44: 7   .align 2 -> 0x46
#   0x46 h1: 0x3333
# Padding bytes are zero.
#
# @expect t0=0x34 t1=0x38 t2=0x40 t3=0x46 s0=0x11111111 s1=0x22222222 s2=0x3333
# @expect-mem 0x00000034=0x00030201 0x0000003c=0x00000009 0x00000044=0x33330007
# @rars no

.text
main:
    li   t0, b1             # 0x00
    li   t1, w1             # 0x08
    li   t2, w2             # 0x10
    li   t3, h1             # 0x18
    lw   s0, 0(t1)          # 0x20
    lw   s1, 0(t2)          # 0x24
    lhu  s2, 0(t3)          # 0x28
    addi a7, zero, 10       # 0x2c
    ecall                   # 0x30

.data
b1:
    .byte 1, 2, 3
    .align 4
w1:
    .word 0x11111111
    .byte 9
    .align 8
w2:
    .word 0x22222222
    .byte 7
    .align 2
h1:
    .half 0x3333
