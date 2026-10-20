# Loads and stores at an address named by a symbol defined further down.
# Pass 1 cannot tell such a name from a label yet, so the expansion must
# not depend on what the name turns out to be, or `value` (a label after
# the code) would move between the passes: lw rd, NAME is always two
# instructions, a store or an FP access one, and "(NAME)" is an
# expression, not a base register. RARS needs a constant to be defined
# before it is used, hence this file is @rars no.
#
#   LATER = -100, a constant; value: the word 77 after the code
#
# @expect t0=0x5a5a t1=0x5a5a t2=0x5a5a t3=0x5a5a t4=77 t5=77
# @expect-freg ft0=0x00005a5a
# @rars no

    .text
main:
    li   t6, 0x5a5a
    sw   t6, LATER          # sw t6, -100(x0)
    lw   t0, LATER          # lui t0, 0 ; lw t0, -100(t0)
    lw   t1, (LATER)
    flw  ft0, LATER
    fsw  ft0, LATER + 4
    lw   t2, LATER + 4
    lh   t3, LATER
    lw   t4, (value)        # a label, also defined further down
    lw   t5, value

    li   a7, 10
    ecall

    .data
value:
    .word 77
    .equ LATER, -100
