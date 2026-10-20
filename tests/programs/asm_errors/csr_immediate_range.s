# A CSR immediate is 5 bits.
#
# @expect-error "(line 7): CSR immediate 32 is not in 0..31"
# @rars no

main:
    csrrwi t0, fflags, 32
