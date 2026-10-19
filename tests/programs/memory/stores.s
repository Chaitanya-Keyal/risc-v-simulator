# sb, sh and sw write only their own bytes (the low 8, 16 or 32 bits of
# rs2), little-endian, and loads of other widths see the combined result.
#
# @expect s0=0x0000ab00 s1=0xcdefab00 s2=0xcdefab78 s3=0xffffffef s4=0x5678
# @expect s5=0x12345678 s6=0x78 s7=0x12 s8=0
# @rars yes

    .data
buf:
    .space 16

    .text
main:
    la   t0, buf
    li   t1, 0xab
    sb   t1, 1(t0)          # byte 1 only
    lw   s0, 0(t0)          # 0x0000ab00
    li   t2, 0xcdef
    sh   t2, 2(t0)          # bytes 2 and 3
    lw   s1, 0(t0)          # 0xcdefab00
    li   t3, 0x12345678
    sb   t3, 0(t0)          # only the low byte 0x78 is stored
    lw   s2, 0(t0)          # 0xcdefab78
    lb   s3, 2(t0)          # 0xef sign-extends
    sh   t3, 4(t0)          # low half 0x5678 at bytes 4..5
    lhu  s4, 4(t0)
    sw   t3, 8(t0)
    lw   s5, 8(t0)
    lbu  s6, 8(t0)          # little-endian: first byte is 0x78
    lbu  s7, 11(t0)         # last byte is 0x12
    lw   s8, 12(t0)         # never written: still zero

    li   a7, 10
    ecall
