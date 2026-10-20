# A "main:" written before ".text" right after odd-sized data stays where
# it stands, in the data (main - msg = 3), and the code after ".text" is
# padded to a word boundary. A misaligned main cannot be where execution
# starts, so it starts at the first instruction of the .text section, the
# one right after main. RARS does the same, since its main is a data
# address there.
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
