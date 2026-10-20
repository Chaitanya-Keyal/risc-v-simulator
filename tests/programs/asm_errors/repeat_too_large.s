# A RARS "value : count" repetition too big for memory fails at once.
#
# @expect-error "(line 7): data directive writes past end of memory"
# @rars no

.data
buf: .word 0 : 0x100000000000
.text
main:
    nop
