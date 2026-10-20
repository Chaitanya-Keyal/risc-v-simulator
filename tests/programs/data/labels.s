# Where labels are recognised and where they bind:
#   * blanks may separate a label from its colon ("main :", "loop<TAB>:"),
#     also with an instruction on the same line, as the handout and RARS
#     accept;
#   * a label just before a section directive binds where it stands:
#     msg_end comes right after the 3-byte string, although the code that
#     follows is padded to a word boundary (so msg_end - msg = 3);
#   * a label in front of an instruction moves with it to the aligned
#     address (main is word-aligned).
#
# @expect a0=3 a1=0 a2=6 a3=5
# @rars yes

        .data
msg:    .ascii "abc"
msg_end:

        .text
main :
        la   t0, msg
        la   t1, msg_end
        sub  a0, t1, t0
        la   t2, main
        andi a1, t2, 3
        li   a2, 0
        li   t3, 6
loop	:
        addi a2, a2, 1
        blt  a2, t3, loop
done :  li   a3, 5
        li   a7, 10
        ecall
