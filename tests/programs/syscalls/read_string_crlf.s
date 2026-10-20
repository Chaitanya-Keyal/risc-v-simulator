# System call 8 with Windows ("\r\n") and old Mac ("\r") line ends. RARS
# reads lines with Java's readLine, which ends a line at "\n", "\r\n" or a
# lone "\r" and drops the terminator, so no '\r' reaches the buffer and
# "\r\n" is a single line end. a1 = 6 (at most 5 characters) throughout;
# every buffer starts as "********" and its two words are loaded into
# registers afterwards (little-endian, '*' is 0x2a):
#
#   "ab\r\n"      "ab\n\0****"   s0 s1
#   "hello\r\n"   "hello\0**"    s2 s3    exactly full, without the '\r'
#   "cd\r"        "cd\n\0****"   s4 s5    a lone '\r' ends the line too
#   "\r\n"        "\n\0******"   s6 s7    an empty line
#   "42\r\n"      read int 42 -> s8
#
# @stdin "ab\r\nhello\r\ncd\r\r\n42\r\n"
# @expect s0=0x000a6261 s1=0x2a2a2a2a s2=0x6c6c6568 s3=0x2a2a006f
# @expect s4=0x000a6463 s5=0x2a2a2a2a s6=0x2a2a000a s7=0x2a2a2a2a s8=42
# @rars yes

    .data
buf1:
    .ascii "********"
buf2:
    .ascii "********"
buf3:
    .ascii "********"
buf4:
    .ascii "********"

    .text
main:
    la   a0, buf1
    li   a1, 6
    li   a7, 8
    ecall
    la   a0, buf2
    li   a1, 6
    li   a7, 8
    ecall
    la   a0, buf3
    li   a1, 6
    li   a7, 8
    ecall
    la   a0, buf4
    li   a1, 6
    li   a7, 8
    ecall
    li   a7, 5
    ecall
    mv   s8, a0

    la   t0, buf1
    lw   s0, 0(t0)
    lw   s1, 4(t0)
    la   t0, buf2
    lw   s2, 0(t0)
    lw   s3, 4(t0)
    la   t0, buf3
    lw   s4, 0(t0)
    lw   s5, 4(t0)
    la   t0, buf4
    lw   s6, 0(t0)
    lw   s7, 4(t0)

    li   a7, 10
    ecall
