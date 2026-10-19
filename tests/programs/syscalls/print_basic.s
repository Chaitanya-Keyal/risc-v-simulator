# The printing system calls (a7 selects the call, RARS numbering):
#   1  print the signed integer in a0
#   4  print the NUL-terminated string at address a0
#   11 print the character in the low byte of a0
#
# @expect-output "42\n-7\n0\n-2147483648\nA\n"
# @expect-output "Hello, world!\n\tindented, with a tab\n"
# @rars yes

    .data
hello:
    .asciz "Hello, world!\n"
tabbed:
    .asciz "\tindented, with a tab\n"

    .text
main:
    li   a0, 42
    li   a7, 1
    ecall
    li   a0, '\n'
    li   a7, 11
    ecall
    li   a0, -7
    li   a7, 1
    ecall
    li   a0, '\n'
    li   a7, 11
    ecall
    li   a0, 0
    li   a7, 1
    ecall
    li   a0, '\n'
    li   a7, 11
    ecall
    li   a0, 0x80000000     # INT_MIN
    li   a7, 1
    ecall
    li   a0, '\n'
    li   a7, 11
    ecall
    li   a0, 'A'
    li   a7, 11
    ecall
    li   a0, 10             # newline as a plain number
    li   a7, 11
    ecall
    la   a0, hello
    li   a7, 4
    ecall
    la   a0, tabbed
    li   a7, 4
    ecall

    li   a7, 10
    ecall
