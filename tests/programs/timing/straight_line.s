# The ideal pipeline: no instruction depends on one close ahead of it, so
# each leaves one cycle after the one before.
#
# 7 instructions: the first is in WB in cycle 5, the last in cycle 11.
# The ecall reads a7 three instructions after it was written. By then the
# value is in the register file (WB writes before ID reads in the same
# cycle), so not even the stall unit waits, and without a hazard unit the
# program still exits properly.
#
# @expect t0=1 t1=2 t2=3
# @expect-counters */* cycles=11 retired=7 stalls=0 forwards=0
# @expect-counters */* branches=0 mispredicts=0 jal=0 jalr=0 redirects=0 squashed=0
# @expect-counters single-cycle cycles=7
.text
.globl main
main:
    addi t0, x0, 1
    addi t1, x0, 2
    addi t2, x0, 3
    addi a7, x0, 10
    nop
    nop
    ecall
