# How spaces split operands when commas are left out, with this
# assembler's expressions (RARS has none, hence @rars no). A run of spaces
# separates two operands unless an operator is next to it: "end - start",
# "1 << 2" and "~ 0" stay one operand, while "t0 -1" is two because a
# register cannot continue an expression. Text that assembled before keeps
# its meaning: "end -start" is still one operand, "4 (a0)" still an
# offset and its base, and spaces inside parentheses ("( a0 )") never
# separate anything. Parenthesised symbols are still expressions
# ("arr+(4)", "(val)", "%lo(val)"), not base registers.
#
#   end - start = 12, 1 << 2 = 4, ~ 0 = -1, 3 - -1 = 4, (1 + 2) * 3 = 9
#   arr = 10, 20, 30; val = 99 at address 12, so %lo(val) = 12; 'a' - 'A' = 32
#
# @expect t0=12 t1=12 t2=12 t3=4 t4=-1 t5=4 t6=9
# @expect a1=20 a2=30 a3=20 a4=99 a5=32 a6=15 s2=0 s3=2 s4=20 s5=99
# @rars no

    .data
start:
arr:
    .word 10, 20, 30
end:
val:
    .word 99

    .text
main:
    li   t0, end - start
    li   t1 end - start
    li   t2, end -start
    li   t3 1 << 2
    li   t4 ~ 0
    li   t5 3 - -1
    li   t6 (1 + 2) * 3
    la   a0 arr + 4
    lw   a1 0(a0)
    lw   a2 4 (a0)
    lw   a3, arr+(4)
    lw   a4, (val)
    li   a5 'a' - 'A'
    addi a6 a6 %lo(15)
    lui  s0 %hi(arr)
    addi s0 s0 %lo(arr)
    la   s1 arr
    sub  s2 s0 s1           # %hi/%lo rebuild the address of arr
    li   s3 0
    addi s3 s3 -1 + 3       # spaced: one operand, -1 + 3 = 2
    lw   s4, ( a0 )
    lw   s5, %lo(val)       # the address %lo(val), no base register

    li   a7, 10
    ecall
