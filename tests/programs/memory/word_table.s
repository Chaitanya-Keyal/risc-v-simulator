# A loop fills a table of twelve words with 1..12, then a second loop sums
# them back. At the end every word of the table is loaded into a register
# of its own (s1-s11 and a0), so each store is checked on its own and not
# only through the sum.
#
# @expect s0=78 t1=13
# @expect s1=1 s2=2 s3=3 s4=4 s5=5 s6=6 s7=7 s8=8 s9=9 s10=10 s11=11 a0=12

    .data
table:
    .word 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

    .text
main:
    la   t0, table
    li   t1, 1
    li   t2, 12
fill:
    sw   t1, 0(t0)
    addi t0, t0, 4
    addi t1, t1, 1
    bge  t2, t1, fill

    la   t0, table
    li   s0, 0
    li   t3, 12
sum:
    lw   t4, 0(t0)
    add  s0, s0, t4
    addi t0, t0, 4
    addi t3, t3, -1
    bne  t3, zero, sum

    la   t0, table          # the twelve words, one register each
    lw   s1, 0(t0)
    lw   s2, 4(t0)
    lw   s3, 8(t0)
    lw   s4, 12(t0)
    lw   s5, 16(t0)
    lw   s6, 20(t0)
    lw   s7, 24(t0)
    lw   s8, 28(t0)
    lw   s9, 32(t0)
    lw   s10, 36(t0)
    lw   s11, 40(t0)
    lw   a0, 44(t0)

    li   a7, 10
    ecall
