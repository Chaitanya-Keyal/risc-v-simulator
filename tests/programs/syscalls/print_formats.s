# Integer printing in other formats:
#   34 print a0 as 0x followed by 8 hex digits
#   35 print a0 as 32 binary digits
#   36 print a0 as an unsigned decimal
#
# @expect-output "0x0000000a 0xffffffff 0x00000000\n"
# @expect-output "00000000000000000000000000000101 11111111111111111111111111111011\n"
# @expect-output "4294967295 2147483648 7\n"
# @rars yes

    .text
main:
    li   a0, 10
    li   a7, 34
    ecall
    jal  space
    li   a0, -1
    li   a7, 34
    ecall
    jal  space
    li   a0, 0
    li   a7, 34
    ecall
    jal  newline

    li   a0, 5
    li   a7, 35
    ecall
    jal  space
    li   a0, -5
    li   a7, 35
    ecall
    jal  newline

    li   a0, -1
    li   a7, 36
    ecall
    jal  space
    li   a0, 0x80000000
    li   a7, 36
    ecall
    jal  space
    li   a0, 7
    li   a7, 36
    ecall
    jal  newline

    li   a7, 10
    ecall

space:
    li   a0, ' '
    li   a7, 11
    ecall
    ret
newline:
    li   a0, '\n'
    li   a7, 11
    ecall
    ret
