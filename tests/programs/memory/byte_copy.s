# Copies a NUL-terminated string byte by byte (lbu/sb) and checks the copy:
# its length and the sum of its bytes. The string contains a comma, which
# the assembler must keep inside the quotes.
#
# @expect s0=14 s1=1045 s2=72 s3=33 s4=0
# @rars yes

    .data
src:
    .asciz "Hello, RISC-V!"
dst:
    .space 16

    .text
main:
    la   t0, src
    la   t1, dst
copy:
    lbu  t2, 0(t0)
    sb   t2, 0(t1)
    addi t0, t0, 1
    addi t1, t1, 1
    bnez t2, copy           # the NUL is copied too, then we stop

    la   t0, dst
    li   s0, 0              # length
    li   s1, 0              # byte sum
measure:
    add  t3, t0, s0
    lbu  t2, 0(t3)
    beqz t2, done
    add  s1, s1, t2
    addi s0, s0, 1
    j    measure
done:
    lbu  s2, 0(t0)          # 'H'
    lbu  s3, 13(t0)         # '!'
    lbu  s4, 14(t0)         # the copied NUL

    li   a7, 10
    ecall
