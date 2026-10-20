# A bad base register in a load names the register, as the handout does (it used to say "invalid expression").
#
# @expect-error "(line 7): 's12' is not a valid register name"
# @rars no

main:
    lw   a0, 0(s12)
