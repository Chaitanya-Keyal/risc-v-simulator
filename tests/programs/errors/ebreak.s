# ebreak stops the machine with status HALTED (a breakpoint with no
# debugger attached); the instruction after it does not run.
#
# @expect s0=3
# @expect-status HALTED
# @rars no

.text
main:
    li   s0, 3
    ebreak
    li   s0, 4              # never executed
    li   a7, 10
    ecall
