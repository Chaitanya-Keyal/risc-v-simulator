# The same for .balign.
#
# @expect-error "(line 8): .balign 4294967296 is too large"
# @rars no

main:
    nop
    .balign 4294967296
