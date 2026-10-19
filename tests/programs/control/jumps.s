# Unconditional control transfer: jal with and without an explicit link
# register, call/ret, tail, jr, and jalr through a table of function
# addresses (in both the "imm(rs)" and the "rs, imm" operand forms). Only
# results are checked: ra holds addresses, which depend on the layout.
#
# a0: 5 -> double -> 10 -> inc -> 11 -> dec3 -> 8 -> double -> 16
# a1: entering `add101` 4 bytes in skips its first instruction (+100)
#
# @expect a0=16 a1=2 a2=7 a3=9 s0=3
# @rars yes

    .data
table:
    .word inc, double, dec3

    .text
main:
    la   s1, table
    li   a0, 5
    lw   t0, 4(s1)          # double
    jalr ra, 0(t0)
    lw   t0, 0(s1)          # inc
    jalr t0                 # one-operand form links ra
    lw   t0, 8(s1)          # dec3
    jalr ra, t0, 0          # three-operand form
    lw   t0, 4(s1)
    jalr ra, 0(t0)

    la   t0, add101
    li   a1, 1
    jalr ra, 4(t0)          # skip the first instruction of add101

    li   a2, 0
    jal  set7               # jal with an implied ra
    li   a3, 0
    call tail_caller        # tail_caller tail-calls set9, which returns here

    li   s0, 0
    la   t1, landing
    jr   t1                 # jump through a register, no link
    li   s0, 99             # skipped
landing:
    addi s0, s0, 3

    li   a7, 10
    ecall

inc:
    addi a0, a0, 1
    ret
double:
    slli a0, a0, 1
    ret
dec3:
    addi a0, a0, -3
    ret
add101:
    addi a1, a1, 100
    addi a1, a1, 1
    ret
set7:
    li   a2, 7
    ret
tail_caller:
    tail set9               # jump without linking: set9 returns to main
set9:
    li   a3, 9
    ret
