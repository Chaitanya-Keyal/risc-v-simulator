# The ALU idioms that other assemblers spell as pseudo-instructions, written
# as the one real instruction each stands for, and wrap-around arithmetic:
#   bitwise not   xori rd, rs, -1        negate        sub  rd, zero, rs
#   rs == 0       sltiu rd, rs, 1        rs != 0       sltu rd, zero, rs
#   rs < 0        slt  rd, rs, zero      rs > 0        slt  rd, zero, rs
#   copy          mv rd, rs (addi rd, rs, 0)
# Overflow simply wraps modulo 2^32: there are no overflow traps in RISC-V.
#
# @expect s0=-6 s1=-5 s2=1 s3=0 s4=0 s5=1 s6=1 s7=0 s8=5
# @expect a0=0x80000000 a1=0x7fffffff a2=-2 a3=0x80000000 a4=0 a5=0xfffffffe

    .text
main:
    li   t0, 5
    xori s0, t0, -1         # ~5 = -6
    sub  s1, zero, t0       # -5
    sltiu s2, zero, 1       # 1
    sltiu s3, t0, 1         # 0
    sltu s4, zero, zero     # 0
    sltu s5, zero, t0       # 1
    li   t1, -3
    slt  s6, t1, zero       # -3 < 0
    slt  s7, zero, t1       # -3 > 0 is false
    mv   s8, t0

    li   t2, 0x7fffffff
    addi a0, t2, 1          # INT_MAX + 1 wraps to INT_MIN
    li   t3, 0x80000000
    addi a1, t3, -1         # INT_MIN - 1 wraps to INT_MAX
    li   t4, -1
    add  a2, t4, t4         # -1 + -1 = -2
    sub  a3, zero, t3       # -INT_MIN overflows back to INT_MIN
    add  a4, t2, t3         # INT_MAX + INT_MIN = -1 ...
    addi a4, a4, 1          # ... + 1 = 0
    add  a5, t2, t2         # 0x7fffffff * 2 = 0xfffffffe

    li   a7, 10
    ecall
