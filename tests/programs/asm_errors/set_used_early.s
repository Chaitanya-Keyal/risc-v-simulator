# A constant used before a .set that changes it would silently have two values, so it is an error.
#
# @expect-error "(line 8): 'X' is used before this definition with a different value"
# @rars no

main:
    li t0, X
.set X, 1
    li t1, X
.set X, 2
