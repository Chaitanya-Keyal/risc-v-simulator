# Assembler features RARS does not have (hence @rars no): .equ / .set with
# expressions, label arithmetic (label + offset) in la, loads and .word,
# %hi/%lo of label + offset (also as a store offset), arithmetic on
# character literals, .short,
# .balign / .p2align, the .rodata / .bss / .section directives, and two
# labels on one line.
#
# Constants: N = 10, SIZE = N * 4 = 40, MASK = (1 << 5) - 1 = 31,
#            (3 + 4) * 2 - 1 = 13, ~0 = -1, 0x100 >> 4 = 16, 7 % 3 = 1,
#            'a' - 'A' = 32, 6 / 4 = 1, 0xf0 | 0x0f = 255, 0xff & ~0x0f = 240
#
# @expect s0=10 s1=40 s2=31 s3=13 s4=-1 s5=16 s6=1 s7=32 s8=1 s9=255 s10=240
# @expect a0=30 a1=20 a2=0 a3=40 a4=-2 a5=5 a6=0 t3=7 t4=1 t5=1 t6=123
# @rars no

    .equ N, 10
    .equ SIZE, N * 4
    .set MASK, (1 << 5) - 1

    .data
arr:
    .word 10, 20, 30, 40
ptr:
    .word arr + 4           # an address constant with an offset
halfw:
    .short -2
    .balign 4
aligned:
    .word 0x0a0b0c0d
    .p2align 2
twin1: twin2:
    .word 7

    .section .rodata
ro_value:
    .word 5

    .bss
bss_buf:
    .space 8

    .text
main:
    li   s0, N
    li   s1, SIZE
    li   s2, MASK
    li   s3, (3 + 4) * 2 - 1
    li   s4, ~0
    li   s5, 0x100 >> 4
    li   s6, 7 % 3
    li   s7, 'a' - 'A'
    li   s8, 6 / 4
    li   s9, 0xf0 | 0x0f
    li   s10, 0xff & ~0x0f

    la   t0, arr + 8
    lw   a0, 0(t0)          # arr[2] = 30
    lw   a1, arr + 4        # load straight from label + offset: arr[1] = 20
    la   t1, arr
    addi t1, t1, 4
    lw   t2, ptr            # .word arr + 4 holds the same address
    sub  a2, t2, t1         # 0
    lui  t0, %hi(arr + 12)
    lw   a3, %lo(arr + 12)(t0)  # arr[3] = 40
    li   t6, 123
    lui  t1, %hi(bss_buf)
    sw   t6, %lo(bss_buf)(t1)   # %lo as a store offset
    lw   t6, bss_buf        # read it back: 123
    la   t0, halfw
    lh   a4, 0(t0)          # .short is a 16-bit .half
    lw   a5, ro_value       # .rodata is readable data
    lw   a6, bss_buf + 4    # .bss starts out zeroed
    lw   t3, twin2
    la   t0, twin1
    la   t1, twin2
    sub  t4, t1, t0
    seqz t4, t4             # both labels name the same address
    la   t0, aligned
    andi t5, t0, 3
    seqz t5, t5             # .balign 4 made it word-aligned

    li   a7, 10
    ecall
