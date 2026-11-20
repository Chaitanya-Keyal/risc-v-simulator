# Where labels are recognised and where they bind:
#   * blanks may separate a label from its colon ("main :", "loop<TAB>:"),
#     also with an instruction on the same line;
#   * a label binds where it stands: msg_end comes right after the three
#     bytes of msg (msg_end - msg = 3), and main, one filler byte later, is
#     at a multiple of 4 (main & 3 = 0);
#   * a name may have 63 characters.
#
# @expect a0=3 a1=0 a2=6 a3=5 a4=4

        .data
msg:    .byte 97, 98, 99        # "abc"
msg_end:
        .byte 0                 # fills the word: nothing is padded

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
