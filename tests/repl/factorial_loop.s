# Debugger scenario (tests/check_repl.py breaks at 0x0c and 0x20). A loop
# hits its breakpoint again and again: 5! with mul, 7 cycles in the
# pipeline. 0x0c stops before each mul, so the hits show t2 = 1, 1, 2, 6
# and 24 (never one iteration behind or ahead); 0x20 stops before the exit
# with t2 = 120.

    .text
main:
    addi t1, zero, 1        # 0x00  i
    addi t2, zero, 1        # 0x04  product
    addi t3, zero, 6        # 0x08
loop:
    mul  t2, t2, t1         # 0x0c
    addi t1, t1, 1          # 0x10
    addi t4, t4, 1          # 0x14  iterations
    bne  t1, t3, loop       # 0x18
    addi a7, zero, 10       # 0x1c
    ecall                   # 0x20
