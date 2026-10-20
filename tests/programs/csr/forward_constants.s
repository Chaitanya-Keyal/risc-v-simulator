# Constants defined further down (.equ) as CSR immediates, a CSR number
# and fence sets. Pass 1 first reads them as 0, or as the value of an
# earlier walk over the source, so their range checks wait until the value
# is final: N - 1 is -1 at first, and U = V - 100 needs a second walk.
#
# @expect s0=2 s1=1 s2=2
# @rars no

main:
        csrrwi zero, fflags, N - 1
        csrr   s0, fflags
        csrrwi zero, fflags, U
        csrr   s1, fflags
        csrrwi zero, FRM_NUM, N - 1
        csrr   s2, frm
        fence  N - 1, N
        li     a7, 10
        ecall

        .equ   N, 3
        .equ   U, V - 100
        .equ   V, 101
        .equ   FRM_NUM, N - 1
