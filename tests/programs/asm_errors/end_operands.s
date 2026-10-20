# .end takes no operands, so a MIPS-style ".end main" cannot silently drop what follows.
#
# @expect-error "(line 8): '.end' takes no operands"
# @rars no

main:
    nop
.end main
