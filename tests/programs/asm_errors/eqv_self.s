# An .eqv text may not use its own name (the substitution would never end).
#
# @expect-error "(line 6): .eqv 'A' cannot refer to itself"
# @rars no

.eqv A A + 1
main:
    li t0, A
