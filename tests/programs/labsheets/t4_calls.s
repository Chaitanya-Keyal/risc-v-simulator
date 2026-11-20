# Lab sheet 4, section 3: calls and returns. Every jal is redirected in IF
# for free, but each of the 18 returns (jalr) costs 2 cycles whatever the
# predictor. Reconstructed from the sheet's tables (219 instructions, 20
# branches, 33 jal, 18 jalr, 15 load-use stalls).
# The sheet's figures with the forwarding unit, cycles (mispredicts):
#   not-taken 278 (2), btfn 278 (2), 1bit 280 (3), 2bit 278 (2); single-cycle 219.
# Each is 219 + 4 + 15 stalls + 2 x (18 jalr + mispredicts).
#
# sum pushes two words per call, and every register is 0 at reset, so main
# first points sp into memory: lui sp, 0x10 gives 0x10000 in one instruction.
# sum_base needs no instruction of its own (a0 is already 0 when the beq
# that leads there is taken), which keeps the count at the sheet's 219.
#
# @expect s0=150 a0=150 s3=15 a7=10
# @expect-output "150"
# @expect-counters single-cycle cycles=219
# @expect-counters forward/not-taken cycles=278 mispredicts=2 branches=20 jal=33 jalr=18
# @expect-counters forward/not-taken stalls=15 retired=219
# @expect-counters forward/btfn cycles=278 mispredicts=2 branches=20 jal=33 jalr=18
# @expect-counters forward/btfn stalls=15 retired=219
# @expect-counters forward/1bit cycles=280 mispredicts=3 branches=20 jal=33 jalr=18
# @expect-counters forward/1bit stalls=15 retired=219
# @expect-counters forward/2bit cycles=278 mispredicts=2 branches=20 jal=33 jalr=18
# @expect-counters forward/2bit stalls=15 retired=219
# RARS has no memory at 0x10000, where this program puts its stack.
# @rars no

.data
bonus:
    .word 5
.text
.globl main
main:
    lui  sp, 0x10           # the stack grows down from 0x10000
    addi a0, zero, 14
    jal  ra, sum            # sum(14) recurses down to sum(0)
    mv   s0, a0
    blt  s0, zero, fail     # never taken
    addi a0, zero, 1
    jal  ra, pick           # pick(1): its branch is not taken
    add  s0, s0, a0
    addi a0, zero, 0
    jal  ra, pick           # pick(0): taken
    add  s0, s0, a0
    addi a0, zero, 1
    jal  ra, pick           # pick(1): not taken
    add  s0, s0, a0
    la   t1, bonus
    lw   t2, 0(t1)
    add  s0, s0, t2         # uses the load right before it
    blt  s0, zero, fail     # never taken
    j    finish
fail:
    addi s0, zero, -1
finish:
    mv   a0, s0
    addi a7, zero, 1
    ecall
    addi a7, zero, 10
    ecall

# sum(n) = n + (n-1) + ... + 0, recursively
sum:
    addi s3, s3, 1          # count the calls
    beq  a0, zero, sum_base # taken only for n == 0
    addi sp, sp, -8
    sw   ra, 4(sp)
    sw   a0, 0(sp)
    addi a0, a0, -1
    jal  ra, sum
    lw   t0, 0(sp)
    add  a0, a0, t0         # uses the load right before it
    lw   ra, 4(sp)
    addi sp, sp, 8
    j    sum_end
sum_base:                   # sum(0) = 0, and a0 is 0 already
sum_end:
    ret

# pick(x) = x ? 10 : 20
pick:
    beq  a0, zero, pick_zero
    addi a0, zero, 10
    ret
pick_zero:
    addi a0, zero, 20
    ret
