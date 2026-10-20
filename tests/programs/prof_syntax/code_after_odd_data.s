# After data of odd size the assembler adds one byte of padding, so the
# code starts at an even address (here 6, after 5 bytes) and a call returns
# where it should. The handout puts the code at 5; its jalr clears bit 0
# of the return address, so the return would land one byte short.
#
# @expect s0=6 a0=10 ra=0x1e
# @rars no

.data
bytes:  .byte 1, 2, 3, 4, 5

.text
main:
        li   s0, main
        li   t0, bytes
        lb   a0, 4(t0)
        jal  ra, double
        addi a7, zero, 10
        ecall

double:
        add  a0, a0, a0
        jalr x0, 0(ra)
