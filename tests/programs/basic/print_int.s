# System call 1 (a7 = 1) prints the signed integer in a0 in decimal, with
# nothing before or after it, so consecutive numbers run together: 42, -7,
# 0 and INT_MIN come out as "42-70-2147483648". a7 = 10 exits.
#
# @expect a0=0x80000000 a7=10
# @expect-output "42-70-2147483648"

    .text
main:
    li   a0, 42
    li   a7, 1
    ecall
    li   a0, -7
    li   a7, 1
    ecall
    li   a0, 0
    li   a7, 1
    ecall
    li   a0, 0x80000000     # INT_MIN
    li   a7, 1
    ecall

    li   a7, 10
    ecall
