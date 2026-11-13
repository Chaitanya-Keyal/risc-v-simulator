# Input read by a program that needs hazard handling. Plain --batch first
# runs it on lab 2's pipeline (no hazard handling), where the addi reads a0
# before the read-int ecall has written it; so it runs again on the
# single-cycle model, which must read the same two lines again (main.c
# records what the first run read and replays it). Every configuration
# must print 142.
#
# @stdin "41\n100\n"
# @expect a0=142 t0=42
# @expect-output "142"

.text
main:
    li   a7, 5
    ecall                   # read int: 41
    addi t0, a0, 1          # uses it at once: needs hazard handling
    li   a7, 5
    ecall                   # read int: 100
    add  a0, t0, a0
    li   a7, 1
    ecall                   # prints 142
    li   a7, 10
    ecall
