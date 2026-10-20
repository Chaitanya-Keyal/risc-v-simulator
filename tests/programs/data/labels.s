# Where labels are recognised and where they bind:
#   * blanks may separate a label from its colon ("main :", "loop<TAB>:"),
#     also with an instruction on the same line, as the handout and RARS
#     accept;
#   * a label just before leaving a data section binds where it stands:
#     msg_end comes right after the 3-byte string, although the code that
#     follows starts after a padding byte (so msg_end - msg = 3);
#   * a label in front of an instruction moves with it past the padding
#     (main is at 4, so main & 3 = 0);
#   * a name may have 63 characters (a longer one is an error, also where
#     it is only used, so it never matches a shorter label).
#
# @expect a0=3 a1=0 a2=6 a3=5 a4=4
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
        j    a_label_name_of_sixty_three_characters_the_longest_name_allowed
        li   a4, 99             # skipped
a_label_name_of_sixty_three_characters_the_longest_name_allowed:
        li   a4, 4
        li   a7, 10
        ecall
