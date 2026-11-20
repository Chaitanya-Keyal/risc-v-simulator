# Copies a NUL-terminated string byte by byte (lbu/sb) and checks the copy:
# its length and the sum of its bytes. The assembler has no string
# directive, so "Hello, RISC-V!" is spelled out as character codes.
#
# @expect s0=14 s1=1045 s2=72 s3=33 s4=0

    .data
src:
    .byte 72, 101, 108, 108, 111, 44, 32      # H e l l o , space
    .byte 82, 73, 83, 67, 45, 86, 33          # R I S C - V !
    .byte 0, 0                                # the NUL, and one byte to fill the word
dst:
    .word 0, 0, 0, 0

    .text
main:
    la   t0, src
    la   t1, dst
copy:
    lbu  t2, 0(t0)
    sb   t2, 0(t1)
    addi t0, t0, 1
    addi t1, t1, 1
    bne  t2, zero, copy     # the NUL is copied too, then we stop

    la   t0, dst
    li   s0, 0              # length
    li   s1, 0              # byte sum
measure:
    add  t3, t0, s0
    lbu  t2, 0(t3)
    beq  t2, zero, done
    add  s1, s1, t2
    addi s0, s0, 1
    j    measure
done:
    lbu  s2, 0(t0)          # 'H'
    lbu  s3, 13(t0)         # '!'
    lbu  s4, 14(t0)         # the copied NUL

    li   a7, 10
    ecall
