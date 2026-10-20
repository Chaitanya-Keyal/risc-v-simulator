# Several read chars (system call 12) in a row, one line each, as in RARS:
# every call returns the first character of the next line, never the
# newline left over from the previous one, also when lines end in "\r\n" or
# in a lone "\r" (RARS reads lines with Java's readLine, which accepts all
# three) and when a line is longer than one character.
#
# @stdin "a\nb\nc\n"
# @stdin "y\r\nn\r\n"
# @stdin "p\rq\r"
# @stdin "first\nsecond\n"
# @expect s0=0x61 s1=0x62 s2=0x63 s3=0x79 s4=0x6e s5=0x70 s6=0x71
# @expect s7=0x66 s8=0x73
# @rars yes

    .text
main:
    li   a7, 12
    ecall
    mv   s0, a0             # 'a'
    li   a7, 12
    ecall
    mv   s1, a0             # 'b'
    li   a7, 12
    ecall
    mv   s2, a0             # 'c'
    li   a7, 12
    ecall
    mv   s3, a0             # 'y', CRLF
    li   a7, 12
    ecall
    mv   s4, a0             # 'n', CRLF
    li   a7, 12
    ecall
    mv   s5, a0             # 'p', lone CR
    li   a7, 12
    ecall
    mv   s6, a0             # 'q', lone CR
    li   a7, 12
    ecall
    mv   s7, a0             # 'f' of "first"
    li   a7, 12
    ecall
    mv   s8, a0             # 's' of "second"

    li   a7, 10
    ecall
