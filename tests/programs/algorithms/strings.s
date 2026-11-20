# String routines on NUL-terminated byte strings: strlen, in-place reverse,
# a palindrome test, and counting vowels.
#   strlen("RISC-V pipeline") = 15; reversed it starts with 'e' (101) and
#   ends with 'R' (82); 5 vowels; "racecar" is a palindrome, "riscv" not.
# The assembler has no string directive, so the strings are spelled out as
# character codes. palindrome calls strlen and keeps ra on the stack: main
# first points sp at the top of a block of words reserved in the data
# (every register is 0 at reset).
#
# @expect s0=15 s1=101 s2=82 s3=5 s4=1 s5=0

    .data
stack:                      # 16 words; palindrome needs one frame of 4
    .word 0, 0, 0, 0, 0, 0, 0, 0
    .word 0, 0, 0, 0, 0, 0, 0, 0
stack_top:
text:                       # "RISC-V pipeline"
    .byte 82, 73, 83, 67, 45, 86, 32, 112
    .byte 105, 112, 101, 108, 105, 110, 101, 0
racecar:                    # "racecar"
    .byte 114, 97, 99, 101, 99, 97, 114, 0
riscv:                      # "riscv"
    .byte 114, 105, 115, 99, 118, 0
vowels:                     # "aeiouAEIOU", and three bytes to fill the word
    .byte 97, 101, 105, 111, 117, 65, 69, 73
    .byte 79, 85, 0, 0, 0, 0

    .text
main:
    la   sp, stack_top
    la   a0, text
    jal  ra, strlen
    mv   s0, a0

    la   a0, text           # reverse in place: swap ends, move inwards
    add  t1, a0, s0
    addi t1, t1, -1         # last character
rev:
    bgeu a0, t1, rev_done
    lbu  t2, 0(a0)
    lbu  t3, 0(t1)
    sb   t3, 0(a0)
    sb   t2, 0(t1)
    addi a0, a0, 1
    addi t1, t1, -1
    j    rev
rev_done:
    la   t0, text
    lbu  s1, 0(t0)
    add  t1, t0, s0
    lbu  s2, -1(t1)

    li   s3, 0              # vowels in the (reversed) text
    la   t0, text
count:
    lbu  t2, 0(t0)
    beq  t2, zero, count_done
    la   t3, vowels
scan:
    lbu  t4, 0(t3)
    beq  t4, zero, next_char  # not a vowel
    beq  t4, t2, is_vowel
    addi t3, t3, 1
    j    scan
is_vowel:
    addi s3, s3, 1
next_char:
    addi t0, t0, 1
    j    count
count_done:

    la   a0, racecar
    jal  ra, palindrome
    mv   s4, a0
    la   a0, riscv
    jal  ra, palindrome
    mv   s5, a0

    li   a7, 10
    ecall

# a0 = length of the string at a0
strlen:
    mv   t0, a0
strlen_loop:
    lbu  t1, 0(t0)
    beq  t1, zero, strlen_done
    addi t0, t0, 1
    j    strlen_loop
strlen_done:
    sub  a0, t0, a0
    ret

# a0 = 1 if the string at a0 reads the same backwards, else 0
palindrome:
    addi sp, sp, -16
    sw   ra, 12(sp)
    sw   a0, 8(sp)
    jal  ra, strlen
    lw   t0, 8(sp)          # left
    add  t1, t0, a0
    addi t1, t1, -1         # right
    li   a0, 1
pal_loop:
    bgeu t0, t1, pal_done
    lbu  t2, 0(t0)
    lbu  t3, 0(t1)
    bne  t2, t3, pal_no
    addi t0, t0, 1
    addi t1, t1, -1
    j    pal_loop
pal_no:
    li   a0, 0
pal_done:
    lw   ra, 12(sp)
    addi sp, sp, 16
    ret
