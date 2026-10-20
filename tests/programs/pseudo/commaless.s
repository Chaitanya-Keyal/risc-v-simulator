# Operands separated by spaces only, as MARS and RARS accept them, for
# instructions and pseudo-instructions alike (directives still need
# commas). Commas and spaces may also be mixed.
#
#   t0 = 10 - 1 = 9; stored at 8(sp) and loaded back twice; t3 = 9 + 9
#   t5 = 7 - 18 = -11; s2 = (7.0 + 7.0) converted = 14; frm = 1 (rtz)
#   ft2 = 14.0, stored at (sp) and loaded back
#
# @expect t0=9 t1=9 t2=9 t3=18 t4=7 t5=-11 s0=0 s1=1 s2=14 s3=1 s4=1
# @expect-freg ft2=14.0
# @expect-output "ok\n"
# @rars yes

    .data
msg:
    .asciz "ok\n"
val:
    .word 7

    .text
main:
    li a7 4
    la a0 msg
    ecall
    li t0 10
    addi t0 t0 -1
    addi sp sp -16
    sw t0 8(sp)
    lw t1 8(sp)
    lw t2 8 (sp)            # a space between the offset and the base
    add t3,t1 t2
    lw t4 val
    sub t5 t4 t3
    sgt s0 t4 t3
    li s1 1
    beq t1 t2 same
    li s1 99
same:
    fcvt.s.w ft0 t4
    fadd.s ft1 ft0 ft0
    fcvt.w.s s2 ft1 rtz
    fsw ft1 (sp)            # an FP register ends its operand too
    flw ft2 (sp)
    li t6 1
    csrw t6 frm
    csrr s3 frm
    fence 1 1
    sltiu s4 t5 -1          # -11 < 0xffffffff unsigned
    addi sp sp 16

    li a7 10
    ecall
