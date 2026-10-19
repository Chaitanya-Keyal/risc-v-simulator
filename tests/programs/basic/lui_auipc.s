# lui, auipc and li constant building.
# lui places a 20-bit value in bits 31:12. An addi after it adds a signed
# 12-bit value, so when bit 11 of the target is set the upper part must be
# one larger. auipc adds to the pc, so only differences between auipc
# results are checked (the absolute values depend on the memory layout).
#
# @expect s0=0x12345000 s1=0xfffff000 s2=0x12345678 s3=0xdeadbeef
# @expect s4=4 s5=4104
# @expect a0=2047 a1=2048 a2=-2049 a3=0x80000000 a4=-1 a5=0x7ffff800 a6=0
# @rars yes

    .text
main:
    lui  s0, 0x12345
    lui  s1, 0xfffff        # negative upper immediate
    lui  s2, 0x12345
    addi s2, s2, 0x678      # 0x12345000 + 0x678
    lui  s3, 0xdeadc        # 0xeef has bit 11 set, so round the upper part up
    addi s3, s3, -273       # 0xdeadc000 - 0x111 = 0xdeadbeef

    auipc t3, 0             # pc of this instruction
    auipc t4, 0             # 4 bytes later
    auipc t5, 1             # 8 bytes later, plus 1 << 12
    sub  s4, t4, t3
    sub  s5, t5, t3         # 8 + 4096

    li   a0, 0x7ff          # fits in addi
    li   a1, 0x800          # needs lui + addi
    li   a2, -2049
    li   a3, 0x80000000
    li   a4, 0xffffffff
    li   a5, 0x7ffff800
    li   a6, 0

    li   a7, 10
    ecall
