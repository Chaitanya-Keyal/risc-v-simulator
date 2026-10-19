# System call 2 prints the float in fa0 the way RARS (Java's
# Float.toString) does: the shortest decimal that reads back as the same
# float, with at least one digit after the point; values below 1e-3 or at
# least 1e7 use scientific notation like 1.0E7; plus NaN, Infinity,
# -Infinity and -0.0.
#
# @expect-output "1.5\n100.0\n0.001\n1.0E7\n1.2345E-5\n3.1415927\n-0.0\n0.1\n"
# @expect-output "123456.79\n9999999.0\n1.0E-4\n0.5\n-2.0\n"
# @expect-output "NaN\nInfinity\n-Infinity\n3.4028235E38\n1.1754944E-38\n1.4E-45\n"
# @rars yes

    .data
vals:
    .float 1.5, 100.0, 0.001, 1e7, 1.2345e-5, 3.14159265, -0.0, 0.1
    .float 123456.789, 9999999.0, 0.0001, 0.5, -2.0
    .word  0x7fc00000       # NaN
    .word  0x7f800000       # +inf
    .word  0xff800000       # -inf
    .word  0x7f7fffff       # FLT_MAX
    .word  0x00800000       # FLT_MIN
    .word  0x00000001       # smallest subnormal
end:

    .text
main:
    la   s0, vals
    la   s1, end
loop:
    flw  fa0, 0(s0)
    li   a7, 2
    ecall
    li   a0, '\n'
    li   a7, 11
    ecall
    addi s0, s0, 4
    blt  s0, s1, loop

    li   a7, 10
    ecall
