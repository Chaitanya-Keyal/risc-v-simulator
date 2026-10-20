# The same for flw, with a register number that does not exist.
#
# @expect-error "(line 7): 'x32' is not a valid register name"
# @rars no

main:
    flw  ft0, 0(x32)
