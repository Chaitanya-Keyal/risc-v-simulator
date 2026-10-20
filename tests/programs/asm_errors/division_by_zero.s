# Division by zero in an expression.
#
# @expect-error "(line 7): division by zero in '7 / (3 - 3)'"
# @rars no

main:
    li t0, 7 / (3 - 3)
