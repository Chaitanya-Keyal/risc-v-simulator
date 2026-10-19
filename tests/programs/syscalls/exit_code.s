# System call 93 exits with the status code in a0 (here 3), like call 10
# but with a code. Nothing after the ecall runs, so s0 keeps its value.
#
# @expect s0=1
# @expect-output "bye"
# @expect-status ECALL_EXIT
# @rars yes

    .data
msg:
    .asciz "bye"

    .text
main:
    li   s0, 1
    la   a0, msg
    li   a7, 4
    ecall
    li   a0, 3
    li   a7, 93
    ecall
    li   s0, 2              # never reached
    li   a7, 10
    ecall
