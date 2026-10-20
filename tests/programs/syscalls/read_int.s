# System call 5 reads a whole line and parses it as a decimal integer, as
# RARS does (Integer.parseInt of the trimmed line): a leading zero does not
# make it octal ("010" is 10, "08" is 8), a + or - sign and spaces or tabs
# around the number are allowed, and the line may end in "\r\n".
#
# @stdin "010\n08\n-0012\n0123\n"
# @stdin "  42  \n+7\n\t-3\t\n-0\n"
# @stdin "2147483647\r\n-2147483648\r\n"
# @expect s0=10 s1=8 s2=-12 s3=123
# @expect s4=42 s5=7 s6=-3 s7=0
# @expect s8=0x7fffffff s9=0x80000000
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
    mv   s7, a0             # "-0"
    li   a7, 5
    ecall
    mv   s8, a0             # INT_MAX, CRLF
    li   a7, 5
    ecall
    mv   s9, a0             # INT_MIN, CRLF

    li   a7, 10
    ecall
