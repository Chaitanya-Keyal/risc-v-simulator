# System call 8 at the end of the input, as in RARS: a last line without a
# newline is still a line (shorter than the buffer, so it gets the newline
# like any other), and once the input is used up every read returns an
# empty line, i.e. a newline and a NUL. a1 = 6 throughout; every buffer
# starts as "********" and its two words are loaded into registers
# afterwards (little-endian, '*' is 0x2a):
#
#   "last", no newline   "last\n\0**"   s0 s1
#   end of input         "\n\0******"   s2 s3
#   end of input again   "\n\0******"   s4 s5
#
# @stdin "last"
# @expect s0=0x7473616c s1=0x2a2a000a s2=0x2a2a000a s3=0x2a2a2a2a
# @expect s4=0x2a2a000a s5=0x2a2a2a2a
# @rars yes

    .data
buf1:
    .ascii "********"
buf2:
    .ascii "********"
buf3:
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

    la   t0, buf1
    lw   s0, 0(t0)
    lw   s1, 4(t0)
    la   t0, buf2
    lw   s2, 0(t0)
    lw   s3, 4(t0)
    la   t0, buf3
    lw   s4, 0(t0)
    lw   s5, 4(t0)

    li   a7, 10
    ecall
