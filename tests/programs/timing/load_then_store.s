# A store whose data is the value loaded just before it. The store needs
# its data in EX (there is no forwarding into MEM), so this is a load-use
# stall like any other. The second load reads back what the store wrote
# one cycle earlier.
#
# forward: 1 stall; forwarded: la's addi, the first load's base, the
#          store's data (from MEM/WB after the stall) = 3.
# stall:   la's addi 2, the first load 2, the store 2 (its data); the
#          second load reads only t0, which is long written: 6 stalls.
#
# @expect t1=41 t2=41
# @expect-counters forward/* cycles=14 retired=9 stalls=1 forwards=3
# @expect-counters stall/*   cycles=19 retired=9 stalls=6 forwards=0
.text
.globl main
main:
    la   t0, value
    lw   t1, 0(t0)
    sw   t1, 4(t0)
    lw   t2, 4(t0)
    addi a7, x0, 10
    nop
    nop
    ecall
.data
value:
    .word 41, 0
