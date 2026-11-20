# The course's first sample program, as handed out: sums the integers 1..10
# in a loop, stores the sum to `result`, prints it and exits.
# `li gp, result` is the course assembler's own form: li with a label loads
# the label's address (lui + addi, like every li). The code starts at 0 and
# the data follows it in source order, so result is at 0x3c:
#   0x00 addi  0x04 addi  0x08 addi  0x0c addi (loop)  0x10 beq  0x14 add
#   0x18 j  0x1c add (done)  0x20-0x24 li gp  0x28 sw  0x2c addi  0x30 ecall
#   0x34 addi  0x38 ecall  0x3c result
# 53 instructions are executed: 3, ten trips of 4, the addi and beq that
# leave the loop, and 8 more.
#
# @expect a0=55 t0=11 t1=55 t2=11 gp=0x3c a7=10
# @expect-output "55"
# @expect-counters single-cycle cycles=53
# RARS rejects li with a label, and gp holds an address of this layout.
# @rars no

.text
.globl main
main:
    addi t0, zero, 0      # t0 = i = 0
    addi t1, zero, 0      # t1 = sum = 0
    addi t2, zero, 11     # t2 = loop bound (exclusive)

loop:
    addi t0, t0, 1        # i++
    beq  t0, t2, done     # if i == 11, exit loop
    add  t1, t1, t0       # sum += i
    j    loop

done:
    add  a0, t1, zero     # a0 = sum (for printing and as "return value")
    li   gp, result       # gp = address of 'result' (li accepts a label operand)
    sw   a0, 0(gp)        # store result to memory

    addi a7, zero, 1      # syscall 1 = print integer in a0
    ecall

    addi a7, zero, 10     # syscall 10 = exit
    ecall

.data
result:
    .word 0
