# An alignment beyond 32 bits is an error (it used to become 0 and crash the assembler with SIGFPE).
#
# @expect-error "(line 8): .align 4294967296 is too large"
# @rars no

main:
    nop
    .align 0x100000000
    nop
