# .equ / .set as in GNU as (RARS has neither, hence @rars no):
#   * the comma after the name may be left out (.equ N 10);
#   * .set may redefine a constant (a counter);
#   * constants may be used before their definition, also when they are
#     computed from labels or from other constants further down: pass 1 is
#     repeated until every value has settled, so LEN is 13 at its first use;
#   * a constant set from a label is an address, so a branch, j, jal, call
#     or tail to such an alias is pc-relative, like one to the label itself;
#   * a negative constant keeps its sign in expressions (NEG / 2 = -4);
#   * .end ends the source: the lines after it are never assembled.
#
# @expect-output "Hello, world\n"
# @expect s0=10 s1=15 s2=2 s3=13 s4=6 s5=20 s6=-4 s7=-4
# @expect a0=1 a1=3 a2=42 a3=7 a4=0
# @rars no

    .equ N 10
    .set MASK (1 << 4) - 1
    .set COUNT, 0
    .set COUNT, COUNT + 1
    .set COUNT, COUNT + 1

    .text
main:
    li   s0, N
    li   s1, MASK
    li   s2, COUNT
    li   s3, LEN            # = msg_end - msg, defined further down
    li   s4, A              # A = B + 1, B = 5: both further down
    li   s5, 100 / D        # D = 5, further down
    li   s6, NEG / 2
    li   s7, NEG >> 1

    li   a0, 1
    beq  zero, zero, to_done    # to_done = done
    li   a0, 2              # skipped
done:
    li   a1, 0
back:
    addi a1, a1, 1
    li   t0, 3
    blt  a1, t0, again      # again = back: three iterations
    j    to_next
    li   a1, 99             # skipped
next:
    call to_func            # a2 = 42
    jal  to_func2           # a3 = 7
    la   a1, msg
    li   a2, LEN
    li   a0, 1
    li   a7, 64             # write(1, msg, LEN)
    ecall
    li   a0, 1
    li   a1, 3
    li   a2, 42
    tail to_exit
    li   a4, 99             # skipped
func:
    li   a2, 42
    ret
func2:
    li   a3, 7
    ret
exit:
    li   a7, 10
    ecall

    .equ again, back
    .equ to_done, done
    .equ to_next, next
    .equ to_func, func
    .set to_func2, func2
    .equ to_exit, exit
    .equ A, B + 1
    .equ B, 5
    .equ D, 5
    .equ NEG, -8
    .equ LEN, msg_end - msg

    .data
msg:
    .ascii "Hello, world\n"
msg_end:

    .end
    Anything here is ignored, even text that is not assembly at all.
