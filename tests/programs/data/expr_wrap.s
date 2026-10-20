# Expressions are evaluated on 64 bits and wrap around (two's complement),
# and instructions take the low 32 bits. No case is undefined or traps
# (RARS has no expressions, hence @rars no):
#   MIN = INT64_MIN = 0x8000000000000000: MIN / -1 = MIN, MIN % -1 = 0,
#   -MIN = MIN, INT64_MAX + 1 = MIN, (1 << 63) * 2 = 0;
#   a shift by 64 or more moves every bit out: << gives 0, >> gives 0 or -1;
#   / and % truncate toward zero: -9 / 2 = -4, -9 % 2 = -1.
#
# @expect s0=0x80000000 s1=0 s2=-1 s3=-1 s4=5 s5=0 s6=0 s7=-1 s8=0 s9=-4
# @expect s10=-1 s11=-7 a0=1
# @rars no

main:
    li   s0, (0x8000000000000000 / -1) >> 32    # 0xffffffff80000000
    li   s1, 0x8000000000000000 % -1
    li   s2, -0x8000000000000000 >> 63
    li   s3, (0x7fffffffffffffff + 1) >> 63
    li   s4, (1 << 63) * 2 + 5
    li   s5, 1 << 64
    li   s6, 1 << 100
    li   s7, -8 >> 64
    li   s8, 8 >> 64
    li   s9, -9 / 2
    li   s10, -9 % 2
    li   s11, 7 / -1
    li   a0, (0x8000000000000000 - 1) >> 62     # INT64_MAX >> 62
    li   a7, 10
    ecall
