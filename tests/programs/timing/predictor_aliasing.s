# Two branches that share one predictor entry.
#
# The table has 64 entries, indexed by pc[7:2]. Branch A is at 0x00c and
# branch B at 0x10c, 256 bytes further on: both use entry 3.
#
#   A  bne t0, x0, far     taken      (t0 = 1)
#   B  beq t0, x0, skip    not taken
#
#   not-taken   A wrong, B right                                  1 mispredict
#   btfn        both go forward: A wrong, B right                 1
#   1bit        A wrong (entry starts not taken) and leaves
#               "taken" behind, which is wrong for B              2
#   2bit        A wrong (counter 1 -> 2), and 2 means taken,
#               which is wrong for B                              2
#
# Without the aliasing the two dynamic predictors would get B right.
# 13 instructions retire: 13 + 4 + 2 x mispredicts cycles.
#
# @expect t0=1 t1=7
# @expect-counters */* retired=13 stalls=0 branches=2
# @expect-counters */not-taken mispredicts=1 cycles=19
# @expect-counters */btfn      mispredicts=1 cycles=19
# @expect-counters */1bit      mispredicts=2 cycles=21
# @expect-counters */2bit      mispredicts=2 cycles=21
# RARS rejects .word in the code segment, which this program needs for its padding.
# @rars no
.text
.globl main
main:
    addi t0, x0, 1          # 0x000
    nop
    nop
    bne  t0, x0, far        # 0x00c: branch A
# 60 nops (0x010 .. 0x0fc), never executed: they only put B 256 bytes after A
    .word 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013
    .word 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013
    .word 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013
    .word 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013
    .word 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013
    .word 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013, 0x00000013
far:
    nop                     # 0x100
    nop
    nop
    beq  t0, x0, skip       # 0x10c: branch B
    addi t1, x0, 7
skip:
    addi a7, x0, 10
    nop
    nop
    ecall
