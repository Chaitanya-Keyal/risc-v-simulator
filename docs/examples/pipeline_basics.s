# A short program for following instructions through the 5-stage pipeline:
# independent instructions, one value forwarded from EX/MEM, and one
# load-use stall. Run it with:
#   ./rvsim docs/examples/pipeline_basics.s --batch --lab 5 --trace
# (lab 5's pipeline: forward, 2bit; plain --batch would be lab 2's, and as
# this program is not hazard-free, the single-cycle run. --pipeline is lab
# sheet 2's pipeline, without forwarding or prediction)
#
# @expect t0=5 t1=7 t2=12 t3=12 t4=13
.data
x:  .word 0

.text
main:
    la   s0, x            # lui + addi
    addi t0, zero, 5
    addi t1, zero, 7
    add  t2, t0, t1       # t1 comes from EX/MEM, t0 from MEM/WB
    sw   t2, 0(s0)
    lw   t3, 0(s0)
    addi t4, t3, 1        # needs the load's value: one load-use stall
    li   a7, 10
    ecall
