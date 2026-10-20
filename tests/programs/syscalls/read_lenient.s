# Input that RARS rejects with a runtime error ("invalid integer input",
# "invalid float input", "invalid char input") is read leniently here, so a
# typo does not stop the program. Read int and read float give the number
# at the start of the line, or 0 if there is none; read char gives '\n' for
# an empty line. At the end of the input read int and read float give 0 and
# read char gives -1. Each read still uses up exactly one line.
#
#   "abc"     read int     s0 = 0
#   ""        read int     s1 = 0
#   "12abc"   read int     s2 = 12
#   "0x10"    read int     s3 = 0 (decimal only: "0", then junk)
#   "pi"      read float   fs0 = 0.0
#   ""        read char    s4 = '\n'
#   end of input: read int s5 = 0, read float fs1 = 0.0, read char s6 = -1
#
# Before each read that should give 0, a0 (or fa0) is set to something
# else, so that the 0 really comes from the read.
#
# @stdin "abc\n\n12abc\n0x10\npi\n\n"
# @expect s0=0 s1=0 s2=12 s3=0 s4=0x0a s5=0 s6=-1
# @expect-freg fs0=0x00000000 fs1=0x00000000
# @rars no

    .text
main:
    li   t0, 0x3f800000     # 1.0
    li   a0, 99
    li   a7, 5
    ecall
    mv   s0, a0
    li   a0, 99
    li   a7, 5
    ecall
    mv   s1, a0
    li   a7, 5
    ecall
    mv   s2, a0
    li   a0, 99
    li   a7, 5
    ecall
    mv   s3, a0
    fmv.w.x fa0, t0
    li   a7, 6
    ecall
    fmv.s fs0, fa0
    li   a7, 12
    ecall
    mv   s4, a0

    li   a0, 99
    li   a7, 5
    ecall
    mv   s5, a0
    fmv.w.x fa0, t0
    li   a7, 6
    ecall
    fmv.s fs1, fa0
    li   a7, 12
    ecall
    mv   s6, a0

    li   a7, 10
    ecall
