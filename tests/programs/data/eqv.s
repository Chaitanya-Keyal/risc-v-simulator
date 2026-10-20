# .eqv as in RARS (Help > Macros): text substitution, like #define. Every
# later line gets the rest of the .eqv line in place of the name, wherever
# the name is a whole word: an operand, a register, a whole instruction, a
# label, part of a memory operand or several data values. Not inside
# strings, character literals or longer names. The comma after the name is
# optional, a text may use a name defined after it (it is expanded where it
# is used), and an .eqv may be repeated with the same text.
#
# @expect-output "0 1 2 3 4 \n"
# @expect t2=5 s0=20 s1=7 s2=0x40490fd0 s3=0x4c s4=0x45 s5=1 s6=3 s7=9
# @expect s8=2
# @rars yes

    .eqv CLEAR_CTR addi CTR, zero, 0    # CTR is defined on the next line
    .eqv CTR t2
    .eqv LIMIT 20           # the form in RARS's help: no comma
    .eqv LIMIT2, 7          # a comma is allowed
    .eqv	LOOPS	5           # so are tabs
    .eqv PI 3.14159
    .eqv PRINT_INT 1
    .eqv LIMIT 20           # the same text again
    .eqv E 99
    .eqv TARGET skip        # a label
    .eqv PAIR 1, 2          # two data values
    .eqv OFF 4
    .EQV UPPER 3
lbl: .eqv ON_LABEL_LINE 9

    .data
pi:
    .float PI
name:
    .asciz "LIMIT"          # strings are left alone
pair:
    .word PAIR

    .text
main:
    CLEAR_CTR
loop:
    mv   a0, CTR
    li   a7, PRINT_INT
    ecall
    li   a0, ' '
    li   a7, 11
    ecall
    addi CTR, CTR, 1
    li   t3, LOOPS
    blt  CTR, t3, loop
    li   a0, '\n'
    li   a7, 11
    ecall

    li   s0, LIMIT
    li   s1, LIMIT2         # a name of its own, not LIMIT then 2
    la   t0, pi
    lw   s2, 0(t0)          # the bits of 3.14159f
    la   t0, name
    lbu  s3, 0(t0)          # 'L'
    li   s4, 'E'            # the character, not 99
    li   s5, 1
    j    TARGET             # j skip
    li   s5, 2
TARGET:                     # skip:
    li   s6, UPPER
    li   s7, ON_LABEL_LINE
    la   t0, pair
    lw   s8, OFF(t0)        # lw s8, 4(t0): the second value of PAIR
    li   a7, 10
    ecall
