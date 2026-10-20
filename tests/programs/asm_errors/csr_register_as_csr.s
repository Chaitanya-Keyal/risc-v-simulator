# A register where a CSR belongs is reported as such.
#
# @expect-error "(line 7): 't1' is not a CSR"
# @rars no

main:
    csrr t0, t1
