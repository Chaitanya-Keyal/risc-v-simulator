# csrw, csrs and csrc with the CSR written as a name or as its number
# (0x001 fflags, 0x002 frm, 0x003 fcsr), and x0 as the source register.
# The CSR is the first operand:
#   csrw csr, rs = csrrw x0, csr, rs    csrs csr, rs = csrrs x0, csr, rs
#   csrc csr, rs = csrrc x0, csr, rs
# csrw with zero clears the CSR, and frm can hold the reserved mode 5.
#
#   csrw frm, t0(2) -> frm 2       csrs fflags, t1(5) -> 0x05
#   csrc fflags, t2(1) -> 0x04     csrw 3, t3(0x7f) -> fcsr 0x7f
#   csrc fcsr, t4(0x0f) -> 0x70    csrs 0x001, t5(0x03) -> 0x73
#   csrw fflags, zero -> 0x60      csrwi frm, 5 ; csrci fcsr, 1 -> 0xa0
#
# @expect s0=2 s1=0x05 s2=0x04 s3=0x7f s4=0x70 s5=0x73 s6=0x60 s7=0xa0
# @expect s8=5 s9=0xa0
# @expect-fflags 0x00
# RARS writes csrw/csrs/csrc with the register first.
# @rars no

    .text
main:
    li   t0, 2
    csrw frm, t0
    csrr s0, frm
    li   t1, 5
    csrs fflags, t1
    csrr s1, fflags
    li   t2, 1
    csrc fflags, t2
    csrr s2, fflags
    li   t3, 0x7f
    csrw 3, t3              # CSR 3 is fcsr
    csrr s3, fcsr
    li   t4, 0x0f
    csrc fcsr, t4
    csrr s4, fcsr
    li   t5, 0x03
    csrs 0x001, t5          # fflags
    csrr s5, fcsr
    csrw fflags, zero
    csrr s6, fcsr
    csrwi frm, 5
    csrci fcsr, 1
    csrr s7, fcsr
    csrrs s8, frm, zero
    csrrw s9, fcsr, x0      # read, then clear everything

    li   a7, 10
    ecall
