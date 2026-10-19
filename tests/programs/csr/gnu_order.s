# CSR and FP-CSR pseudo-instructions in the standard (GNU assembler)
# operand order, plus fence / fence.i, which are no-ops here:
#   csrw csr, rs   = csrrw x0, csr, rs     csrs csr, rs = csrrs x0, csr, rs
#   csrc csr, rs   = csrrc x0, csr, rs
#   fsrmi imm / fsrmi rd, imm      = csrrwi on frm
#   fsflagsi imm / fsflagsi rd, imm = csrrwi on fflags
# RARS uses the reversed order "csrw rs, csr" and lacks fsrmi / fsflagsi,
# so this file is @rars no.
#
# @expect s0=3 s1=0x07 s2=0x05 s3=3 s4=1 s5=0x05 s6=0x1a s7=0x1a
# @expect-fflags 0x1a
# @rars no

    .text
main:
    li   t0, 3
    csrw frm, t0            # frm = rup
    csrr s0, frm
    li   t1, 0x07
    csrs fflags, t1         # set NX, UF, OF
    csrr s1, fflags
    li   t2, 0x02
    csrc fflags, t2         # clear UF
    csrr s2, fflags
    fsrmi s3, 1             # swap: s3 = old frm (3), frm = rtz
    frrm s4
    fsflagsi s5, 0x1a       # swap: s5 = old fflags (0x05)
    frflags s6
    fence
    fence.i
    fsrmi 0                 # frm back to rne
    frflags s7

    li   a7, 10
    ecall
