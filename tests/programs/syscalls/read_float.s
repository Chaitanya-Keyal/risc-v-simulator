# System call 6 reads a whole line and parses it as a float, as RARS does
# (Float.parseFloat of the line after Java's trim(), which strips every
# character up to the space, NUL and the other control characters included,
# not only spaces and tabs). The line may end in "\r\n" or a lone "\r", a
# 100-character line (97 zeros, then 1.5) is still one number, and Java has
# a single NaN, so "-NaN" reads as the canonical NaN. The read int at the
# end gets the line after the long one.
#
# @stdin "  2.5  \n\t-1.25\t\r\n1e3\r.5\n-0\n"
# @stdin "\x01\x1f 0.75\x00\x0b\n"
# @stdin "Infinity\n-NaN\n0x1p-2\n2.5f\n"
# @stdin "00000000000000000000000000000000000000000000000000"
# @stdin "000000000000000000000000000000000000000000000001.5\n"
# @stdin "7\n"
# @expect-freg fs0=2.5 fs1=-1.25 fs2=1000.0 fs3=0.5 fs4=0x80000000
# @expect-freg fs5=0.75 fs6=0x7f800000 fs7=nan fs8=0.25 fs9=2.5 fs10=1.5
# @expect s0=7
# @rars yes

    .text
main:
    li   a7, 6
    ecall
    fmv.s fs0, fa0          # "  2.5  "
    li   a7, 6
    ecall
    fmv.s fs1, fa0          # "\t-1.25\t", CRLF
    li   a7, 6
    ecall
    fmv.s fs2, fa0          # "1e3", lone CR
    li   a7, 6
    ecall
    fmv.s fs3, fa0          # ".5"
    li   a7, 6
    ecall
    fmv.s fs4, fa0          # "-0"
    li   a7, 6
    ecall
    fmv.s fs5, fa0          # control characters around "0.75"
    li   a7, 6
    ecall
    fmv.s fs6, fa0          # "Infinity"
    li   a7, 6
    ecall
    fmv.s fs7, fa0          # "-NaN"
    li   a7, 6
    ecall
    fmv.s fs8, fa0          # "0x1p-2"
    li   a7, 6
    ecall
    fmv.s fs9, fa0          # "2.5f"
    li   a7, 6
    ecall
    fmv.s fs10, fa0         # 97 zeros, then 1.5
    li   a7, 5
    ecall
    mv   s0, a0             # "7"

    li   a7, 10
    ecall
