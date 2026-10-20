# System call 12 reads a whole line and returns its first character, as
# RARS does, so the rest of the line and its newline are used up and the
# next read of any kind starts on the next line:
#
#   "d"   then read int "21"       s0 = 'd', s1 = 21
#   "x"   then read float "2.5"    s2 = 'x', fs0 = 2.5
#   "y"   then read string "hi"    s3 = 'y', s4 = "hi\n\0" (as a word)
#   "pqr" then read int "7"        s5 = 'p' ("qr" is dropped), s6 = 7
#
# @stdin "d\n21\nx\n2.5\ny\nhi\npqr\n7\n"
# @expect s0=0x64 s1=21 s2=0x78 s3=0x79 s4=0x000a6968 s5=0x70 s6=7
# @expect-freg fs0=2.5
# @rars yes

    .data
buf:
    .space 8

    .text
main:
    li   a7, 12
    ecall
    mv   s0, a0
    li   a7, 5
    ecall
    mv   s1, a0

    li   a7, 12
    ecall
    mv   s2, a0
    li   a7, 6
    ecall
    fmv.s fs0, fa0

    li   a7, 12
    ecall
    mv   s3, a0
    la   a0, buf
    li   a1, 8
    li   a7, 8
    ecall
    la   t0, buf
    lw   s4, 0(t0)          # 'h' 'i' '\n' NUL, little-endian

    li   a7, 12
    ecall
    mv   s5, a0
    li   a7, 5
    ecall
    mv   s6, a0

    li   a7, 10
    ecall
