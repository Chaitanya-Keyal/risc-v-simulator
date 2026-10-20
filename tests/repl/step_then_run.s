# Debugger scenario (tests/check_repl.py steps the pipeline 6 cycles, then
# breaks at 0x14 and 0x1c). 'step' counts clock cycles in the pipeline, so
# when 'run' starts, two instructions have committed (pc = 0x08) and the
# divide is already in flight; with forwarding, the addis at 0x0c and 0x10
# are too, and 0x14 waits in IF/ID. The run must still stop before 0x14,
# which has not issued: only the oldest instruction that has not committed
# (the divide) gets past the breakpoints, as in the single-cycle model run
# from pc = 0x08. The stops show t2 = 14, t4 = 2 and t5 = 0, then t6 = 4.

    .text
main:
    addi t0, zero, 100      # 0x00
    addi t1, zero, 7        # 0x04
    div  t2, t0, t1         # 0x08  25 cycles in the pipeline
    addi t3, zero, 1        # 0x0c
    addi t4, zero, 2        # 0x10
    addi t5, zero, 3        # 0x14
    addi t6, zero, 4        # 0x18
    addi a7, zero, 10       # 0x1c
    ecall                   # 0x20
