# A fence set is 0..15 or the letters i, o, r, w (operands used to be ignored silently).
#
# @expect-error "(line 7): '16' is not a fence set (0..15, or i, o, r, w in that order)"
# @rars no

main:
    fence 16, 1
