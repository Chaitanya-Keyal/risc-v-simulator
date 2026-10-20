# System call 5 reads a whole line and parses it as a decimal integer, as
# RARS does (Integer.parseInt of the line after Java's trim()): a leading
# zero does not make it octal ("010" is 10, "08" is 8), a + or - sign is
# allowed, so is anything trim() strips around the number (every character
# up to the space: spaces, tabs, NUL and the other control characters), and
# the line may end in "\r\n" or a lone "\r" (Java's readLine). One line is
# 100 characters long (98 zeros, then 99).
#
# @stdin "010\n08\n-0012\n0123\n"
# @stdin "  42  \n+7\n\t-3\t\n-0\r"
# @stdin "2147483647\r\n-2147483648\r\n"
# @stdin "00000000000000000000000000000000000000000000000000"
# @stdin "00000000000000000000000000000000000000000000000099\n"
# @stdin "\x00\x01 -15\x1f\x0c\n"
# @expect s0=10 s1=8 s2=-12 s3=123
# @expect s4=42 s5=7 s6=-3 s7=0
# @expect s8=0x7fffffff s9=0x80000000 s10=99 s11=-15
# @rars yes

    .text
main:
    li   a7, 5
    ecall
    mv   s0, a0             # "010"
    li   a7, 5
    ecall
    mv   s1, a0             # "08"
    li   a7, 5
    ecall
    mv   s2, a0             # "-0012"
    li   a7, 5
    ecall
    mv   s3, a0             # "0123"
    li   a7, 5
    ecall
    mv   s4, a0             # "  42  "
    li   a7, 5
    ecall
    mv   s5, a0             # "+7"
    li   a7, 5
    ecall
    mv   s6, a0             # "\t-3\t"
    li   a7, 5
    ecall
    mv   s7, a0             # "-0", lone CR
    li   a7, 5
    ecall
    mv   s8, a0             # INT_MAX, CRLF
    li   a7, 5
    ecall
    mv   s9, a0             # INT_MIN, CRLF
    li   a7, 5
    ecall
    mv   s10, a0            # 98 zeros, then 99
    li   a7, 5
    ecall
    mv   s11, a0            # control characters around "-15"

    li   a7, 10
    ecall
