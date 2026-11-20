# The course's second sample program, as handed out: a byte store, the same
# byte loaded back sign-extended (lb) and zero-extended (lbu), and a signed
# branch that is taken.
#   a0 = 0xfffffff6   -10: lb of the byte 0xf6
#   a1 = 0x000000f6   lbu of the same byte
#   a2 = 1            3 < 7, so the blt skips the j and reaches set_true
# buf follows the 0x38 bytes of code (li t0, buf is lui + addi):
#   0x00-0x04 li t0  0x08 addi  0x0c sb  0x10 lb  0x14 lbu  0x18 addi
#   0x1c addi  0x20 addi  0x24 blt  0x28 j  0x2c addi (set_true)
#   0x30 addi (after)  0x34 ecall  0x38 buf
#
# @expect a0=0xfffffff6 a1=0x000000f6 a2=1 t0=0x38 t1=-10 t2=3 t3=7
# RARS rejects li with a label, and t0 holds an address of this layout.
# @rars no

.text
.globl main
main:
    li   t0, buf            # t0 = address of buf

    addi t1, zero, -10      # t1 = -10
    sb   t1, 0(t0)          # store low byte of -10 (0xf6) at buf[0]

    lb   a0, 0(t0)          # sign-extended reload -> 0xfffffff6
    lbu  a1, 0(t0)          # zero-extended reload -> 0x000000f6

    addi t2, zero, 3
    addi t3, zero, 7
    addi a2, zero, 0        # a2 = 0 by default

    blt  t2, t3, set_true   # 3 < 7 is true -> a2 should end up 1
    j    after

set_true:
    addi a2, zero, 1

after:
    addi a7, zero, 10       # exit
    ecall

.data
buf:
    .byte 0
