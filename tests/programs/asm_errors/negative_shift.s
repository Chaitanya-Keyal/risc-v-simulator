# A shift by a negative amount is an error (it used to shift by the amount mod 64).
#
# @expect-error "(line 7): negative shift count in '1 << -1'"
# @rars no

main:
    li t0, 1 << -1
