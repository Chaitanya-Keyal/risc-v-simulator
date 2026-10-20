# csrw/csrs/csrc in the operand order RARS uses, register first:
#   csrw rs, csr = csrrw x0, csr, rs    csrs rs, csr = csrrs x0, csr, rs
#   csrc rs, csr = csrrc x0, csr, rs
# (csr/gnu_order.s has the standard order, csrw csr, rs; both assemble to
# the same words.) The CSR may be given by number, and x0 / zero as the
# register clears it. csrwi/csrsi/csrci, csrr and the csrr* instructions
# put the CSR in the same place in both assemblers.
#
#   csrw t0(2), frm -> frm 2       csrs t1(5), fflags -> 0x05
#   csrc t2(1), fflags -> 0x04     csrw t3(0x7f), 3 (fcsr) -> 0x7f
#   csrc t4(0x0f), fcsr -> 0x70    csrs t5(0x03), 0x001 -> 0x73
#   csrw zero, fflags -> 0x60      csrwi frm, 5 ; csrci fcsr, 1 -> 0xa0
#
# @expect s0=2 s1=0x05 s2=0x04 s3=0x7f s4=0x70 s5=0x73 s6=0x60 s7=0xa0
# @expect s8=5 s9=0xa0
# @expect-fflags 0x00
# @rars yes

    .text
main:
    li   t0, 2
    csrw t0, frm
    csrr s0, frm
    li   t1, 5
    csrs t1, fflags
    csrr s1, fflags
    li   t2, 1
    csrc t2, fflags
    csrr s2, fflags
    li   t3, 0x7f
    csrw t3, 3              # CSR 3 is fcsr
    csrr s3, fcsr
    li   t4, 0x0f
    csrc t4, fcsr
    csrr s4, fcsr
    li   t5, 0x03
    csrs t5, 0x001          # fflags
    csrr s5, fcsr
    csrw zero, fflags
    csrr s6, fcsr
    csrwi frm, 5
    csrci fcsr, 1
    csrr s7, fcsr
    csrrs s8, frm, zero
    csrrw s9, fcsr, x0      # read, then clear everything

    li   a7, 10
    ecall
