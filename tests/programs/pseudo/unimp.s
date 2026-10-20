# unimp, the GNU assembler's "unimplemented" instruction, is
# csrrw x0, cycle, x0 (0xc0001073): a write to the read-only cycle CSR, so
# executing it is an illegal instruction and nothing after it runs. RARS
# has no unimp, hence @rars no.
#
# @expect s0=1
# @expect-status ILLEGAL_INSTRUCTION
# @rars no

    .text
main:
    li   s0, 1
    unimp
    li   s0, 2              # never executed
    li   a7, 10
    ecall
