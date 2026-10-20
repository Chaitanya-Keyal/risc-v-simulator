# Each pseudo-instruction takes as many instructions as in RARS, so code
# addresses match: la measures the distances between the labels of the
# (never executed) block below. 4 bytes: sgt, sgtu, zext.b, b, jr/jalr rs,
# imm, fgt.s, fge.s, frsr, fssr, csrw/csrs/csrc rs, csr, fence 1, 1, and a
# load or store at a 12-bit address. 8 bytes: sext.b, sext.h, zext.h, and
# an access to any other address or through a temporary register. An
# address is 12-bit if it is in -2048..2047 as a 32-bit value: 0xfffff800
# (-2048) and 'a' (97) are, 2048, 0x800 and -2049 are not. A store or an
# FP access at an address named by a constant is one instruction too.
#
# @expect s0=4 s1=4 s2=8 s3=8 s4=4 s5=8 s6=4 s7=8 s8=8 s9=4 s10=8 s11=8
# @expect a0=12 a1=24 a2=12 a3=16 a4=32 a5=24
# @rars yes

    .eqv NEAR, -100

    .text
main:
    la   t0, m0
    la   t1, m1
    sub  s0, t1, t0         # sgt
    la   t0, m2
    sub  s1, t0, t1         # sgtu
    la   t1, m3
    sub  s2, t1, t0         # sext.b
    la   t0, m4
    sub  s3, t0, t1         # sext.h
    la   t1, m5
    sub  s4, t1, t0         # zext.b
    la   t0, m6
    sub  s5, t0, t1         # zext.h
    la   t1, m7
    sub  s6, t1, t0         # lw at -100
    la   t0, m8
    sub  s7, t0, t1         # lw at 0x12345
    la   t1, m9
    sub  s8, t1, t0         # lh at 0x12345
    la   t0, m10
    sub  s9, t0, t1         # sw at -100
    la   t1, m11
    sub  s10, t1, t0        # sw at 0x12345 through t2
    la   t0, m12
    sub  s11, t0, t1        # flw at 0x12345 through t2
    la   t1, m13
    sub  a0, t1, t0         # flw, fsw, lb at 12-bit addresses
    la   t0, m14
    sub  a1, t0, t1         # b, jr, jalr, fgt.s, fge.s, fence
    la   t1, m15
    sub  a2, t1, t0         # frsr, fssr (both forms)
    la   t0, m16
    sub  a3, t0, t1         # csrw, csrs, csrc in RARS order, csrr
    la   t1, m17
    sub  a4, t1, t0         # 2047, -2048, 0xfffff800, 'a', NEAR: 12-bit
    la   t0, m18
    sub  a5, t0, t1         # 2048, -2049, 0x800: not 12-bit

    li   a7, 10
    ecall

m0:  sgt    t0, t1, t2
m1:  sgtu   t0, t1, t2
m2:  sext.b t0, t1
m3:  sext.h t0, t1
m4:  zext.b t0, t1
m5:  zext.h t0, t1
m6:  lw     t0, -100
m7:  lw     t0, 0x12345
m8:  lh     t0, 0x12345
m9:  sw     t0, -100
m10: sw     t0, 0x12345, t2
m11: flw    ft0, 0x12345, t2
m12: flw    ft0, -100
     fsw    ft0, 2047
     lb     t0, -2048
m13: b      m0
     jr     t0, 4
     jalr   t0, -4
     fgt.s  t0, ft0, ft1
     fge.s  t0, ft0, ft1
     fence  1, 1
m14: frsr   t1
     fssr   t1
     fssr   t1, t2
m15: csrw   t0, frm
     csrs   t0, fflags
     csrc   t0, fflags
     csrr   t0, fcsr
m16: lw     t0, 2047
     lw     t0, -2048
     lw     t0, 0xfffff800
     sw     t0, 0xfffff800
     lb     t0, 'a'
     sw     t0, NEAR
     flw    ft0, NEAR
     fsw    ft0, NEAR
m17: lw     t0, 2048
     lw     t0, -2049
     lh     t0, 0x800
m18:
