# The course assembler's `.align n` pads to the next multiple of n BYTES
# (other assemblers align to 2^n). The code is 0x40 bytes, so the data
# starts at 0x40:
#   0x40 b1: 1 2 3   .align 4 -> 0x44
#   0x44 w1: 0x11111111, 0x48: 9   .align 8 -> 0x50
#   0x50 w2: 0x22222222, 0x54: 7   .align 2 -> 0x56
#   0x56 h1: 0x3333
# Padding bytes are zero: s3, s4 and s5 load the words that contain them.
#
# @expect t0=0x40 t1=0x44 t2=0x50 t3=0x56 s0=0x11111111 s1=0x22222222 s2=0x3333
# @expect s3=0x00030201 s4=0x00000009 s5=0x33330007
# RARS aligns to 2^n bytes and rejects li with a label.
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
    lw   s3, 0(t0)          # 0x2c  1 2 3 and one padding byte
    lw   s4, 4(t1)          # 0x30  9 and three padding bytes
    lw   s5, 4(t2)          # 0x34  7, one padding byte, then h1
    addi a7, zero, 10       # 0x38
    ecall                   # 0x3c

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
