# Data before code and no `main` label. Layout is flat in source order,
# so arr sits at address 0 and the code after it (0x0c); with no main
# label, execution starts at the first instruction of the .text section.
#
# @expect t0=0 t1=5 t2=7 s0=12
# @expect-mem 0x00000000=0x00000005 0x00000008=0x00000007
# @rars no

.data
arr:
    .word 5, 6, 7

.text
start:
    li   t0, arr            # 0
    lw   t1, 0(t0)
    lw   t2, 8(t0)
    add  s0, t1, t2
    addi a7, zero, 10
    ecall
