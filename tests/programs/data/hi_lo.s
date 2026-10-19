# Absolute addressing with %hi / %lo: lui loads the upper 20 bits of an
# address (rounded so that adding the sign-extended low 12 bits works),
# and the low part goes into an addi or straight into a load offset.
# (%lo as a store offset is in expressions.s: RARS rejects it.)
#
# @expect s0=77 s1=88 s2=99 s3=1 s4=4242
# @rars yes

    .data
first:
    .word 77
second:
    .word 88
third:
    .word 99
out:
    .word 0

    .text
main:
    lui  t0, %hi(first)
    addi t0, t0, %lo(first) # full address in t0
    lw   s0, 0(t0)
    lui  t1, %hi(second)
    lw   s1, %lo(second)(t1)    # low part as the load offset
    lui  t2, %hi(third)
    lw   s2, %lo(third)(t2)
    la   t3, first          # same address as the %hi/%lo pair
    sub  t4, t3, t0
    seqz s3, t4
    li   t5, 4242
    lui  t6, %hi(out)
    addi t6, t6, %lo(out)
    sw   t5, 0(t6)
    lw   s4, out

    li   a7, 10
    ecall
