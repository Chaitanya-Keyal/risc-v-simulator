# A .space bigger than memory fails at once (pass 1 used to loop once per byte, practically forever).
#
# @expect-error "(line 8): data directive writes past end of memory"
# @rars no

main:
    nop
    .space 0x1000000000000
