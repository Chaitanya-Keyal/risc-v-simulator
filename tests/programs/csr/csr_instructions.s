# Zicsr instructions on the floating-point CSRs. fcsr (0x003) holds frm in
# bits 7:5 and fflags in bits 4:0; frm (0x002) and fflags (0x001) are
# views of those fields, so writing one is visible through the others.
# Every CSR instruction returns the OLD value in rd:
#   csrrw  rd, csr, rs   csr = rs
#   csrrs  rd, csr, rs   csr |= rs     (rs = x0: a pure read, no write)
#   csrrc  rd, csr, rs   csr &= ~rs
#   csrrwi / csrrsi / csrrci: the same with a 5-bit immediate
#
#   step                     old value (rd)   fcsr afterwards
#   csrrw  fcsr, 0x7f        0                0x7f  (frm 3, fflags 0x1f)
#   csrrwi frm, 1            3                0x3f
#   csrrc  fflags, 0x03      0x1f             0x3c
#   csrrci fcsr, 0x10        0x3c             0x2c
#   csrrsi fflags, 1         0x0c             0x2d
#   csrrc  fcsr, 0xe0        0x2d             0x0d
#   csrrw  fflags, 5         0x0d             0x05
#   csrrw  fcsr, 0xad        0x05             0xad  (frm 5 can be stored)
#
# @expect s0=0 s1=0x7f s2=3 s3=0x1f s4=3 s5=0x3f s6=0x1f s7=0x3c s8=0x3c
# @expect s9=0x2c s10=0x0c s11=0x2d a0=0x2d a1=0x0d a2=0x0d a3=5 a4=5 a5=0xad
# @expect-fflags 0x0d
# @rars yes

    .text
main:
    li     t0, 0x7f
    csrrw  s0, fcsr, t0
    csrrs  s1, fcsr, zero   # read without writing
    csrr   s2, frm
    csrr   s3, fflags
    csrrwi s4, frm, 1       # frm = rtz
    csrr   s5, fcsr
    li     t1, 0x03
    csrrc  s6, fflags, t1   # clear NX and UF
    csrr   s7, fcsr
    csrrci s8, fcsr, 0x10   # clear NV
    csrr   s9, fcsr
    csrrsi s10, fflags, 1   # set NX
    csrr   s11, fcsr
    li     t2, 0xe0
    csrrc  a0, fcsr, t2     # clear the whole frm field
    csrr   a1, fcsr
    li     t3, 5
    csrrw  a2, fflags, t3
    csrr   a3, fcsr
    li     t4, 0xad
    csrrw  a4, fcsr, t4     # frm = 5 is reserved, but the CSR stores it
    csrr   a5, fcsr
    li     t5, 0x0d
    csrrw  zero, fcsr, t5   # back to frm = rne, fflags = 0x0d

    li     a7, 10
    ecall
