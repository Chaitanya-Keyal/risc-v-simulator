# One loop branch, executed three times: taken, taken, not taken.
#
#   not-taken   wrong on both taken ones                          2 mispredicts
#   btfn        backward, so predicted taken: wrong on the exit   1
#   1bit        starts not taken: wrong on the first; remembers
#               taken; wrong again on the exit                    2
#   2bit        counter 1 -> wrong (N), 2 -> right (T),
#               3 -> wrong on the exit                            2
#
# 19 instructions retire (3 + 3 x 4 + 4). The decrement is three
# instructions ahead of the branch, so no data hazards. A correctly
# predicted taken branch costs nothing: IF already fetched the target.
# cycles = 19 + 4 + 2 x mispredicts.
#
# @expect t0=0
# @expect-counters */* retired=19 stalls=0 branches=3 jal=0 jalr=0
# @expect-counters */not-taken mispredicts=2 redirects=2 squashed=4 cycles=27
# @expect-counters */btfn      mispredicts=1 redirects=1 squashed=2 cycles=25
# @expect-counters */1bit      mispredicts=2 redirects=2 squashed=4 cycles=27
# @expect-counters */2bit      mispredicts=2 redirects=2 squashed=4 cycles=27
.text
.globl main
main:
    addi t0, x0, 3
    nop
    nop
loop:
    addi t0, t0, -1
    nop
    nop
    bne  t0, x0, loop
    addi a7, x0, 10
    nop
    nop
    ecall
