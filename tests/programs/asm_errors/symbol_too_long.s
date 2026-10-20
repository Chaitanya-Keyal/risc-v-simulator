# A name longer than any symbol can be (63 characters) is an error where it is used, so it never matches a shorter label.
#
# @expect-error "(line 7): symbol name too long: 'a_label_name_of_sixty_four_characters_which_is_one_longer_than_63'"
# @rars no

main:
    j a_label_name_of_sixty_four_characters_which_is_one_longer_than_63
