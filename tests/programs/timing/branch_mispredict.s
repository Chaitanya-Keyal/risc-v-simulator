# A taken branch that every predictor gets wrong: it goes forward (btfn
# says not taken) and has no history (the 1-bit table starts not taken,
# the 2-bit counters start at weakly not taken).
#
# The branch resolves in EX. By then the two instructions after it have
# been fetched; both are squashed and the target is fetched in the next
# cycle: 2 cycles lost.
#
# 8 instructions retire (the two addi after the branch never do):
# 8 + 4 + 2 = 14 cycles. No data hazards: the branch reads t0 three
# instructions after it was written.
#
# @expect t0=1 t1=0 t2=0
# @expect-counters */* cycles=14 retired=8 stalls=0
# @expect-counters */* branches=1 mispredicts=1 jal=0 jalr=0 redirects=1 squashed=2
.text
.globl main
main:
    addi t0, x0, 1
    nop
    nop
    bne  t0, x0, target
    addi t1, x0, 99         # wrong path
    addi t2, x0, 99         # wrong path
target:
    addi a7, x0, 10
    nop
    nop
    ecall
