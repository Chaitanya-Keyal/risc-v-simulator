# Debugger scenario (tests/check_repl.py breaks at 0x10 and 0x18 and shows
# 8 bytes at 0x30). A stop before a store must leave memory untouched. In
# the pipeline the store would otherwise do its MEM step in the very cycle
# the instruction before it commits. 0x10 stops before the sw (buf still
# 0); 0x18 stops before the sb in the loop, 4 times, each time with one
# more byte written.

    .text
main:
    la   t0, buf            # 0x00, 0x04
    addi t1, zero, 0x55     # 0x08
    addi t2, zero, 4        # 0x0c
    sw   t1, 0(t0)          # 0x10
    addi t0, t0, 4          # 0x14
loop:
    sb   t2, 0(t0)          # 0x18
    addi t0, t0, 1          # 0x1c
    addi t2, t2, -1         # 0x20
    bnez t2, loop           # 0x24
    addi a7, zero, 10       # 0x28
    ecall                   # 0x2c

    .data
buf:
    .word 0, 0              # 0x30
