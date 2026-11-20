# `li reg, label`, the course assembler's way to load an address: the same
# lui + addi pair as any li, for a data label and a code label alike. The
# code address is then called through jalr, the function returns with
# jalr zero, 0(ra), and the result is printed with system call 1.
#   0x00-0x04 li s0  0x08 lw  0x0c-0x10 li t0  0x14 jalr  0x18 mv
#   0x1c addi  0x20 addi  0x24 ecall  0x28 addi  0x2c ecall
#   0x30 func  0x34 jalr  0x38 value
#
# @expect s0=0x38 s1=1234 t0=0x30 s2=99 ra=0x18 a0=1234
# @expect-output "1234"
# RARS rejects li with a label, and the addresses are those of this layout.
# @rars no

.text
main:
    li   s0, value          # address of value
    lw   s1, 0(s0)
    li   t0, func           # address of func
    jalr ra, 0(t0)          # call it; ra = 0x18
    mv   s2, a0
    addi a0, s1, 0
    addi a7, zero, 1        # print 1234
    ecall
    addi a7, zero, 10
    ecall

func:
    addi a0, zero, 99
    jalr zero, 0(ra)        # return

.data
value:
    .word 1234
