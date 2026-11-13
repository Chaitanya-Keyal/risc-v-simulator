# A program whose stale operand, on lab 2's pipeline (no hazard handling),
# would loop reading input: t2 is read before "li t1, 1" has written t1, so
# the loop counter starts at 0 and the loop runs about 2^32 times. Plain
# --batch must stop that trial run at the first stale instruction (before
# it commits), so it never waits for input the correct run does not read,
# and rerun single-cycle with the one line read so far. Every configuration
# reads one line and prints 5.
#
# @stdin "5\n"
# @expect a0=5 t2=0
# @expect-output "5"

.text
main:
    li   t1, 1
    addi t2, t1, 0          # stale without hazard handling: t2 = 0, not 1
    li   a7, 5
    nop
    nop
loop:
    ecall                   # read int (a7 set three instructions earlier)
    addi t2, t2, -1
    nop
    nop
    bne  t2, zero, loop     # correct: one read; stale: billions
    li   a7, 1
    nop
    nop
    ecall
    li   a7, 10
    nop
    nop
    ecall
