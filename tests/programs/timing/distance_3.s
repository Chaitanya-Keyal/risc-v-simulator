# A result used three instructions later needs no hazard handling at all:
# the producer is in WB when the consumer is in ID, and WB writes the
# register file before ID reads it.
#
# @expect t0=5 t1=6
# @expect-counters */* cycles=12 retired=8 stalls=0 forwards=0
.text
.globl main
main:
    addi t0, x0, 5
    nop
    nop
    addi t1, t0, 1
    addi a7, x0, 10
    nop
    nop
    ecall
