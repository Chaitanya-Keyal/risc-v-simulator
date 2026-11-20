# Lab sheet 4, section 7: a forward branch that alternates T N T N T N T N,
# which no per-branch history can learn. Reconstructed from the sheet's
# description and tables (50 instructions, 16 branches, 4 jal).
# The sheet's figures with the forwarding unit, cycles (mispredicts):
#   not-taken 76 (11), btfn 64 (5), 1bit 74 (10), 2bit 74 (10); single-cycle 50.
# Each is 50 + 4 + 2 per mispredict: nothing stalls, and the four jal cost
# nothing because IF redirects a jal itself.
#
# @expect t0=0 s1=4 s2=4 a0=8 a7=10
# @expect-output "8"
# @expect-counters single-cycle cycles=50
# @expect-counters forward/not-taken cycles=76 mispredicts=11 branches=16 jal=4 retired=50
# @expect-counters forward/btfn cycles=64 mispredicts=5 branches=16 jal=4 retired=50
# @expect-counters forward/1bit cycles=74 mispredicts=10 branches=16 jal=4 retired=50
# @expect-counters forward/2bit cycles=74 mispredicts=10 branches=16 jal=4 retired=50

.text
.globl main
main:
    addi t0, zero, 8        # 8 iterations, counting down
loop:
    andi t2, t0, 1
    beq  t2, zero, even     # forward branch: T N T N T N T N
    addi s1, s1, 1          # odd count
    j    join
even:
    addi s2, s2, 1          # even count
join:
    addi t0, t0, -1
    bne  t0, zero, loop     # loop branch: 7 x T, then N
    add  a0, s1, s2
    addi a7, zero, 1
    ecall
    addi a7, zero, 10
    ecall
