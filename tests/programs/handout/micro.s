# micro.s as handed out with the course's forwarding lab: five instructions
# with two distance-1 dependences and one at distance 2, small enough to
# trace by hand.
#   forwarding unit: nothing stalls, 5 + 4 = 9 cycles
#   stall unit: I2, I3 and the ecall (it reads a7) each wait 2 cycles for
#     the instruction right before them to reach WB: 6 stalls, 15 cycles
#
# @expect t0=5 t1=15 t2=20 a7=10
# @expect-counters single-cycle cycles=5
# @expect-counters forward/2bit cycles=9 stalls=0 retired=5
# @expect-counters stall/2bit cycles=15 stalls=6 retired=5

.text
.globl main
main:
    addi t0, zero, 5      # I1 @0x00
    addi t1, t0, 10       # I2 @0x04 RAW on t0, distance 1
    add  t2, t1, t0       # I3 @0x08 RAW on t1 (d=1) and t0 (d=2)
    addi a7, zero, 10     # I4 @0x0c
    ecall                 # I5 @0x10
