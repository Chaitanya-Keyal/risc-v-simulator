# Loads and stores to a constant address, as RARS expands them:
#   lw rd, addr        = lw rd, addr(x0)            for addr in -2048..2047
#   lw rd, addr        = lui rd, %hi ; lw rd, %lo(rd)       any other address
#   sw rs, addr        = sw rs, addr(x0)            12-bit addresses only
#   sw rs, addr, rt    = lui rt, %hi ; sw rs, %lo(rt)       any address
#   flw fd, addr [, rt] and fsw fs, addr [, rt] like sw (no register to spare)
# and the same for lh/lhu/lb/lbu and sh/sb. The temporary register keeps
# %hi(addr) << 12: 0xfffff000 here, 0 for -2047. The addresses near the top
# of memory are the stack segment here and memory-mapped I/O space in RARS,
# which both simulators let a program read and write.
#
#   word at -100: 0x12345678, then byte -99 = 0xff -> 0x1234ff78
#   word at 0xfffff000: 0x0badf00d, half +2 = 0xffff, byte +1 = 0x80
#
# @expect s0=0x12345678 s1=0x5678 s2=0x1234 s3=0x12 s4=0x78
# @expect s5=0x1234ff78 s6=0x1234ff78 s7=0x0badf00d s8=0x0badf00d
# @expect s9=0xfffff00d s10=0xffff800d s11=0x80
# @expect t4=0xfffff000 t5=0xfffff000 t6=0xfffff000 a0=0xfffff000 a1=0
# @expect a2=0xfffff000
# @expect-freg ft0=0x1234ff78 ft1=0x0badf00d
# @rars yes

    .text
main:
    li   t1, 0x12345678
    sw   t1, -100
    lw   s0, -100
    lh   s1, -100
    lhu  s2, -98
    lb   s3, -97
    lbu  s4, -100
    li   t2, -1
    sb   t2, -99
    lw   s5, -100
    flw  ft0, -100
    fsw  ft0, -96
    lw   s6, -96

    li   t3, 0x0badf00d
    sw   t3, 0xfffff000, t4
    lw   s7, 0xfffff000
    flw  ft1, 0xfffff000, t5
    fsw  ft1, 0xfffff004, t6
    lw   s8, 0xfffff004
    sh   t2, 0xfffff002, a0
    lw   s9, 0xfffff000
    li   t3, 0x80
    sb   t3, 0xfffff001, a2
    lw   s10, 0xfffff000
    li   a1, 7
    sb   t3, -2047, a1      # a 12-bit address and a temporary: lui a1, 0
    lbu  s11, -2047

    li   a7, 10
    ecall
