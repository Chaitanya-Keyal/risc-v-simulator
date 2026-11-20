# Uses the stack for a local array: grow the frame, fill eight words with
# the squares 1, 4, ..., 64, read them back in reverse and restore sp.
# Every register is 0 at reset, so main first points sp at the top of a
# block of words reserved in the data. Only computed values are checked,
# not sp itself.
#
# @expect s0=204 s1=336 s2=1

    .data
stack:                      # 16 words; the frame below takes 8
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
stack_top:

    .text
main:
    la   sp, stack_top
    mv   s3, sp             # remember the original sp
    addi sp, sp, -32        # eight words of locals
    li   t0, 0              # i
    li   t1, 0              # i * i
fill:
    slli t2, t0, 1          # (i + 1)^2 = i^2 + 2i + 1
    add  t1, t1, t2
    addi t1, t1, 1
    slli t2, t0, 2
    add  t2, sp, t2
    sw   t1, 0(t2)          # local[i] = (i + 1)^2
    addi t0, t0, 1
    li   t3, 8
    blt  t0, t3, fill

    li   s0, 0              # plain sum: 204
    li   s1, 0              # order-dependent sum of k * local[7 - k]: 336
    li   t0, 7
    li   t4, 0              # k
read:
    slli t2, t0, 2
    add  t2, sp, t2
    lw   t1, 0(t2)
    add  s0, s0, t1
    mv   t5, zero           # k * local, by repeated addition
    mv   t6, t4
weigh:
    beq  t6, zero, weighed
    add  t5, t5, t1
    addi t6, t6, -1
    j    weigh
weighed:
    add  s1, s1, t5
    addi t4, t4, 1
    addi t0, t0, -1
    bge  t0, zero, read

    addi sp, sp, 32         # pop the frame
    sub  t5, sp, s3
    sltiu s2, t5, 1         # sp is back where it started

    li   a7, 10
    ecall
