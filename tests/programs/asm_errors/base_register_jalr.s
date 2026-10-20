# The same for jalr.
#
# @expect-error "(line 7): 't9' is not a valid register name"
# @rars no

main:
    jalr ra, 4(t9)
