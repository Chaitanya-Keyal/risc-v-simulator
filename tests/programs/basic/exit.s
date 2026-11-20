# System call 10 (a7 = 10) ends the program: nothing after that ecall runs,
# although the pipeline has fetched the next instructions by then. So s0
# keeps its value and 7 is printed once, not twice.
#
# @expect s0=1 a0=7 a7=10
# @expect-output "7"

    .text
main:
    li   s0, 1
    li   a0, 7
    li   a7, 1
    ecall                   # prints 7
    li   a7, 10
    ecall                   # exit
    li   s0, 2              # never reached
    li   a7, 1
    ecall                   # would print 7 again
