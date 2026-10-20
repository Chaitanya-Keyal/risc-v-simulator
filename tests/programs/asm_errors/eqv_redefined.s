# An .eqv name may be repeated only with the same text, as in RARS.
#
# @expect-error "(line 7): 'A' is already defined by .eqv as '1'"
# @rars no

.eqv A 1
.eqv A 2
main:
    nop
