# A loop fills a table of twelve words with 1..12, then a second loop sums
# them back. Every word is checked: run_tests.py asks for one --dump-mem
# per @expect-mem word, so this also checks that any number of --dump-mem
# options works (only the first 8 used to be printed).
#
# @expect s0=78 t1=13
# @expect-mem 0x00=1 0x04=2 0x08=3 0x0c=4 0x10=5 0x14=6
# @expect-mem 0x18=7 0x1c=8 0x20=9 0x24=10 0x28=11 0x2c=12
# @rars yes

    .data
table:
    .space 48               # 0x00..0x2f in this simulator's layout

    .text
main:
    la   t0, table
    li   t1, 1
    li   t2, 12
fill:
    sw   t1, 0(t0)
    addi t0, t0, 4
    addi t1, t1, 1
    ble  t1, t2, fill

    la   t0, table
    li   s0, 0
    li   t3, 12
sum:
    lw   t4, 0(t0)
    add  s0, s0, t4
    addi t0, t0, 4
    addi t3, t3, -1
    bnez t3, sum

    li   a7, 10
    ecall
