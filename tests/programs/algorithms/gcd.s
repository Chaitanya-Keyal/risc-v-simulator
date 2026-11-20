# Greatest common divisor two ways, called as functions: Euclid's algorithm
# with remu, and the subtraction-only version. lcm(a, b) = a / gcd * b.
#   gcd(1071, 462) = 21    gcd(48, 180) = 12    lcm(21, 6) = 42
# lcm calls gcd_rem, so it keeps ra and its arguments on the stack: main
# first points sp at the top of a block of words reserved in the data
# (every register is 0 at reset).
#
# @expect s0=21 s1=12 s2=42 s3=21

    .data
stack:                      # 16 words; lcm needs one frame of 4
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
stack_top:

    .text
main:
    la   sp, stack_top
    li   a0, 1071
    li   a1, 462
    jal  ra, gcd_rem
    mv   s0, a0
    li   a0, 48
    li   a1, 180
    jal  ra, gcd_sub
    mv   s1, a0
    li   a0, 21
    li   a1, 6
    jal  ra, lcm
    mv   s2, a0
    li   a0, 462            # argument order must not matter
    li   a1, 1071
    jal  ra, gcd_sub
    mv   s3, a0

    li   a7, 10
    ecall

# a0 = gcd(a0, a1) by repeated remainders
gcd_rem:
    beq  a1, zero, gcd_rem_done
    remu t0, a0, a1
    mv   a0, a1
    mv   a1, t0
    j    gcd_rem
gcd_rem_done:
    ret

# a0 = gcd(a0, a1) by repeated subtraction (a0, a1 > 0)
gcd_sub:
    beq  a0, a1, gcd_sub_done
    bltu a0, a1, gcd_sub_swap
    sub  a0, a0, a1
    j    gcd_sub
gcd_sub_swap:
    sub  a1, a1, a0
    j    gcd_sub
gcd_sub_done:
    ret

# a0 = lcm(a0, a1), a nested call of gcd_rem
lcm:
    addi sp, sp, -16
    sw   ra, 12(sp)
    sw   a0, 8(sp)
    sw   a1, 4(sp)
    jal  ra, gcd_rem        # a0 = gcd
    lw   t0, 8(sp)
    lw   t1, 4(sp)
    divu t0, t0, a0         # a / gcd
    mul  a0, t0, t1         # ... * b
    lw   ra, 12(sp)
    addi sp, sp, 16
    ret
