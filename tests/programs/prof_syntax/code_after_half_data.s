# The handout lays a program out flat in source order and puts the code
# right after the data, even when the data ends 2 bytes past a word
# boundary: here main is at 6. Calls and returns work there (jalr only
# clears bit 0), so the assembler keeps that layout, and the output with
# --single-cycle is byte-for-byte the handout simulator's.
#
# @expect s0=6 t1=1 t2=3 a0=8 ra=0x26
# @expect-output "8"
# @rars no

.data
nums:   .half 1, 2, 3

.text
main:
        li   s0, main
        li   t0, nums
        lh   t1, 0(t0)
        lh   t2, 4(t0)
        add  a0, t1, t2
        jal  ra, double
        addi a7, zero, 1
        ecall
        addi a7, zero, 10
        ecall

double:
        add  a0, a0, a0
        jalr x0, 0(ra)
