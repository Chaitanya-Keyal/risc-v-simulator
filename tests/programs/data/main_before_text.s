# A "main:" written in .data just before ".text", right after odd-sized
# data, is a data label: it stays where it stands (main - msg = 3), and the
# code after ".text" starts at the next even address. An odd main cannot be
# where execution starts, so it starts at the first instruction of the
# .text section, the one right after main. RARS does the same, since its
# main is a data address there.
#
# @expect a0=3 a1=7
# @rars yes

        .data
msg:    .ascii "abc"
main:
        .text
        la   t0, msg
        la   t1, main
        sub  a0, t1, t0
        li   a1, 7
        li   a7, 10
        ecall
