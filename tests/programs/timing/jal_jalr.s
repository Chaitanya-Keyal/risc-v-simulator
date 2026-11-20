# A call and a return. The jal is recognised in IF (its target is in the
# instruction itself), so the next fetch is already the function: no
# cycle lost. The return is a jalr; its target is in a register, IF
# cannot know it, and it costs 2 cycles under every predictor.
#
# 9 instructions retire and there is one redirect: 9 + 4 + 2 = 15 cycles.
# No data hazards: the jalr reads ra four instructions after the jal
# wrote it.
#
# @expect t0=7
# @expect-counters */* cycles=15 retired=9 stalls=0
# @expect-counters */* branches=0 mispredicts=0 jal=1 jalr=1 redirects=1 squashed=2
.text
.globl main
main:
    jal  ra, func
    addi a7, x0, 10
    nop
    nop
    ecall
func:
    addi t0, x0, 7
    nop
    nop
    jalr x0, 0(ra)
