# The same for a store (it used to say "expected 'rs2, offset(rs1)'").
#
# @expect-error "(line 7): 's12' is not a valid register name"
# @rars no

main:
    sw   a0, 0(s12)
