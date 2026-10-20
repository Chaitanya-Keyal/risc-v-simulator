# System call 8 reads one whole line into the buffer at a0, as RARS does:
# at most a1 - 1 characters, then a newline if the line was shorter, then a
# NUL. The rest of a longer line is dropped, so the next read starts on the
# next line. a1 = 1 stores only the NUL and a1 = 0 nothing at all, but both
# still use up a line. Every buffer starts as "********" and its two words
# are loaded into registers afterwards (little-endian, '*' is 0x2a):
#
#   a1 = 6, "hi"         "hi\n\0****"   s0 s1    shorter: newline added
#   a1 = 6, "hello"      "hello\0**"    s2 s3    exactly full: no newline
#   a1 = 6, "abcdefgh"   "abcde\0**"    s4 s5    too long: "fgh" dropped
#   a1 = 6, "xy"         "xy\n\0****"   s6 s7    the next line
#   a1 = 8, "Alexandra"  "Alexand\0"    s8 s9    then read int "20" -> s10
#   a1 = 1, "skip"       "\0*******"    t3
#   a1 = 0, "skip too"   "********"     t4       then read int "33" -> s11
#
# @stdin "hi\nhello\nabcdefgh\nxy\n"
# @stdin "Alexandra\n20\n"
# @stdin "skip\nskip too\n33\n"
# @expect s0=0x000a6968 s1=0x2a2a2a2a s2=0x6c6c6568 s3=0x2a2a006f
# @expect s4=0x64636261 s5=0x2a2a0065 s6=0x000a7978 s7=0x2a2a2a2a
# @expect s8=0x78656c41 s9=0x00646e61 s10=20
# @expect t3=0x2a2a2a00 t4=0x2a2a2a2a s11=33
# @rars yes

    .data
short:
    .ascii "********"
full:
    .ascii "********"
long:
    .ascii "********"
next:
    .ascii "********"
name:
    .ascii "********"
size1:
    .ascii "********"
size0:
    .ascii "********"

    .text
main:
    la   a0, short
    li   a1, 6
    li   a7, 8
    ecall
    la   a0, full
    li   a1, 6
    li   a7, 8
    ecall
    la   a0, long
    li   a1, 6
    li   a7, 8
    ecall
    la   a0, next
    li   a1, 6
    li   a7, 8
    ecall

    la   a0, name
    li   a1, 8
    li   a7, 8
    ecall
    li   a7, 5
    ecall
    mv   s10, a0

    la   a0, size1
    li   a1, 1
    li   a7, 8
    ecall
    la   a0, size0
    li   a1, 0
    li   a7, 8
    ecall
    li   a7, 5
    ecall
    mv   s11, a0

    la   t0, short
    lw   s0, 0(t0)
    lw   s1, 4(t0)
    la   t0, full
    lw   s2, 0(t0)
    lw   s3, 4(t0)
    la   t0, long
    lw   s4, 0(t0)
    lw   s5, 4(t0)
    la   t0, next
    lw   s6, 0(t0)
    lw   s7, 4(t0)
    la   t0, name
    lw   s8, 0(t0)
    lw   s9, 4(t0)
    la   t0, size1
    lw   t3, 0(t0)
    la   t0, size0
    lw   t4, 0(t0)

    li   a7, 10
    ecall
