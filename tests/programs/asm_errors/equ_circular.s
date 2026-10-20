# Constants defined in terms of each other have no value.
#
# @expect-error "(line 8): 'A' depends on a circular definition"
# @rars no

main:
    li t0, A
.equ A, B
.equ B, A
