# Debugger scenario (tests/check_repl.py breaks at 0x08, 0x0c, 0x10, 0x18).
# With multi-cycle units (--latency hp, one of the configurations
# check_repl.py runs) the divide spends 25 cycles in the pipeline's divider
# while the independent addis behind it finish first (out-of-order
# completion). Each
# stop must still show exactly the single-cycle state before the
# breakpoint instruction: at 0x0c the divide has completed (t2 = 14) and
# t3 is still 0; at 0x10, t3 = 1 and t4 = 0.

    .text
main:
    addi t0, zero, 100      # 0x00
    addi t1, zero, 7        # 0x04
    div  t2, t0, t1         # 0x08  25 cycles with --latency hp
    addi t3, zero, 1        # 0x0c
    addi t4, zero, 2        # 0x10
    addi t5, zero, 3        # 0x14
    addi a7, zero, 10       # 0x18
    ecall                   # 0x1c
