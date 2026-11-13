# The lab sheet's ideal-pipeline example: five independent instructions,
# then the exit. Nothing depends on anything else (with --pipeline the
# ecall reads a7 only in WB, by which time the addi before it has written
# it), so the pipeline never stalls or flushes: 7 instructions take 7 + 4 =
# 11 cycles, CPI 1.571, against 7 cycles in the single-cycle model.
#
#   ./rvsim docs/examples/no_hazards.s --pipeline --diagram
#
# Elsewhere the ecall reads a7 in ID, right behind the addi: forwarded
# with --lab 5 (11 cycles), 2 stalls with --hazard stall (13), and stale
# with no hazard handling, so plain --batch shows the single-cycle run.
#
# @expect x1=10 x2=20 x3=30 x4=40 x5=50
# @rars no

main:
        addi x1, x0, 10
        addi x2, x0, 20
        addi x3, x0, 30
        addi x4, x0, 40
        addi x5, x0, 50
        addi a7, zero, 10
        ecall
