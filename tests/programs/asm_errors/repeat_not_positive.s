# A repeat count must be positive (RARS rejects 0 too).
#
# @expect-error "(line 7): repeat count 0 is not positive"
# @rars no

.data
buf: .word 1 : 0
.text
main:
    nop
