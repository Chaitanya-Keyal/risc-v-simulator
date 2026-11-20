# Data before code. The layout is flat in source order, so arr sits at
# address 0 and the code follows it at 0x0c. Execution starts at the label
# main, wherever that is, not at address 0.
#
# @expect t0=0 t1=5 t2=7 s0=12
# RARS rejects li with a label and keeps its data at another address.
# @rars no

.data
arr:
    .word 5, 6, 7

.text
main:
    li   t0, arr            # 0
    lw   t1, 0(t0)
    lw   t2, 8(t0)
    add  s0, t1, t2
    addi a7, zero, 10
    ecall
