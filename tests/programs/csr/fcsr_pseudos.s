# The floating-point CSR pseudo-instructions, and field widths:
#   frcsr rd / fscsr rs / fscsr rd, rs     read / write / swap fcsr
#   frrm rd  / fsrm rs  / fsrm rd, rs      the same for frm
#   frflags rd / fsflags rs / fsflags rd, rs   the same for fflags
#   csrr rd, csr = csrrs rd, csr, x0;  csrwi / csrsi / csrci csr, imm
# Writes keep only the implemented bits: 8 for fcsr, 3 for frm and 5 for
# fflags; the upper bits of fcsr read as zero.
#
#   fscsr 0xffffff00      -> fcsr 0x00            frcsr          = 0
#   fscsr s1, 0x1ff       -> s1 = 0, fcsr 0xff    frcsr/frrm/frflags = 0xff/7/0x1f
#   fsrm s5, 2            -> s5 = 7, fcsr 0x5f
#   fsrm 0x40             -> frm = 0x40 & 7 = 0   frrm           = 0
#   fsflags s8, 0x3f      -> s8 = 0x1f, fflags = 0x3f & 0x1f = 0x1f
#   csrwi fflags, 0x15; csrci fflags, 5; csrsi fflags, 2 -> fflags 0x12
#
# Counters: two rdinstret reads around one nop differ by exactly 2 (the
# first rdinstret and the nop retire in between). Cycle counts depend on
# the microarchitecture, so a2 only checks that rdcycle grew by at least 2.
#
# @expect s0=0 s1=0 s2=0xff s3=7 s4=0x1f s5=7 s6=0x5f s7=0 s8=0x1f s9=0x1f
# @expect s10=0x15 s11=0x12 a0=0 a1=2 a2=1
# @expect-fflags 0x00
# @varies t4 t5 t6
# @rars yes

    .text
main:
    li   t0, 0xffffff00
    fscsr t0
    frcsr s0
    li   t0, 0x1ff
    fscsr s1, t0
    frcsr s2
    frrm s3
    frflags s4
    li   t1, 2
    fsrm s5, t1
    frcsr s6
    li   t2, 0x40
    fsrm t2
    frrm s7
    li   t3, 0x3f
    fsflags s8, t3
    frflags s9
    csrwi fflags, 0x15
    csrr s10, fflags
    csrci fflags, 0x05
    csrsi fflags, 0x02
    csrr s11, fcsr
    fscsr zero
    frcsr a0

    rdinstret t4
    nop
    rdinstret t5
    sub  a1, t5, t4         # exactly 2
    rdcycle t4
    nop
    rdcycle t5
    sub  t6, t5, t4
    sltiu a2, t6, 2         # 1 if the difference is below 2...
    xori a2, a2, 1          # ... so flip it: 1 means at least 2

    li   a7, 10
    ecall
