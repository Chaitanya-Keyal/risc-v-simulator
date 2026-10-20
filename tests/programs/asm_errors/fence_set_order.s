# The letters of a fence set come in the order i, o, r, w.
#
# @expect-error "(line 7): 'wr' is not a fence set (0..15, or i, o, r, w in that order)"
# @rars no

main:
    fence wr, rw
