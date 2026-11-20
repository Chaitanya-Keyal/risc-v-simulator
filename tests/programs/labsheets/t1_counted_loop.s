# Lab sheet 4, section 4: one loop, four guesses. The program is the sheet's
# (it shows the loop and elides the ending; printing the sum and exiting
# gives its 37 instructions). The bne runs T T T T T T T T T N. With the
# forwarding unit nothing stalls, so the predictors differ only in how often
# they guess that branch wrong. The sheet's figures, cycles (mispredicts):
#   not-taken 59 (9), btfn 43 (1), 1bit 45 (2), 2bit 45 (2); single-cycle 37.
# Each is 37 + 4 + 2 per mispredict.
#
# @expect t0=0 t1=55 a0=55 a7=10
# @expect-output "55"
# @expect-counters single-cycle cycles=37
# @expect-counters forward/not-taken cycles=59 mispredicts=9 branches=10 retired=37
# @expect-counters forward/btfn cycles=43 mispredicts=1 branches=10 retired=37
# @expect-counters forward/1bit cycles=45 mispredicts=2 branches=10 retired=37
# @expect-counters forward/2bit cycles=45 mispredicts=2 branches=10 retired=37

.text
.globl main
main:
    addi t0, zero, 10
    addi t1, zero, 0
loop:
    add  t1, t1, t0
    addi t0, t0, -1
    bne  t0, zero, loop
    mv   a0, t1
    addi a7, zero, 1
    ecall
    addi a7, zero, 10
    ecall
