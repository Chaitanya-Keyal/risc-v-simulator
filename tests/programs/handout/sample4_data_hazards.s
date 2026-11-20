# The course's data-hazard sample, as handed out: one block per hazard class
# (EX/MEM and MEM/WB dependences, distance 3, x0, load-use, the store-data
# port, a branch on values still in the pipeline). Prints 36.
# 29 instructions are executed (the addi behind the taken beq is not). With
# the forwarding unit only the two load-use pairs of block D stall, and the
# beq, a forward branch taken on its only execution, is mispredicted by
# every predictor: 29 + 4 + 2 + 2 = 37 cycles.
#
# @expect t0=5 t1=15 t2=20 t3=5 t4=8 t5=9 t6=8 s0=1 s1=2 s2=3 s3=15
# @expect s4=7 s5=8 s6=20 s7=28 s8=36 s9=36 s10=4 s11=4 a0=36 gp=0x78
# @expect-output "36"
# @expect-counters single-cycle cycles=29
# @expect-counters forward/2bit cycles=37 stalls=2 mispredicts=1 retired=29
# RARS puts the data elsewhere, so gp (an address) would differ.
# @rars no

.text
.globl main
main:
# ---- Block A: EX/MEM hazards, three in a row ------------------------
    addi t0, zero, 5        # t0 = 5
    addi t1, t0, 10         # t0 at distance 1       -> t1 = 15
    add  t2, t1, t0         # t1 at 1, t0 at 2       -> t2 = 20
    sub  t3, t2, t1         # t2 at 1, t1 at 2       -> t3 = 5

# ---- Block B: MEM/WB hazards, and distance 3 (no hazard) ------------
    addi t4, zero, 8        # t4 = 8
    addi t5, zero, 9        # independent
    add  t6, t4, zero       # t4 at distance 2       -> t6 = 8
    addi s0, zero, 1        # independent
    addi s1, zero, 2        # independent
    add  s2, s0, s1         # s0 at 3, s1 at 2       -> s2 = 3

# ---- Block C: x0 is never a dependency -----------------------------
    addi zero, t0, 99       # dst = x0: nothing to depend on
    add  s3, zero, t1       # reads x0: no hazard    -> s3 = 15

# ---- Block D: load-use ---------------------------------------------
    la   gp, data           # lui + addi: itself a distance-1 pair
    lw   s4, 0(gp)          # gp at distance 1       -> s4 = 7
    addi s5, s4, 1          # LOAD-USE               -> s5 = 8
    lw   s6, 4(gp)          # s6 = 20
    add  s7, s6, s5         # LOAD-USE on s6         -> s7 = 28

# ---- Block E: the store-data port ----------------------------------
    add  s8, s7, s5         # s8 = 36
    sw   s8, 8(gp)          # s8 at distance 1, as src2
    lw   s9, 8(gp)          # s9 = 36

# ---- Block F: a branch whose operands are still in the pipe --------
    addi s10, zero, 4
    addi s11, zero, 4
    beq  s10, s11, show     # s11 at 1, s10 at 2; taken
    addi s9, zero, 0        # squashed -- must never execute

show:
    add  a0, s9, zero       # a0 = 36
    addi a7, zero, 1
    ecall                   # print a0

    addi a7, zero, 10
    ecall                   # exit

.data
data:
    .word 7
    .word 20
    .word 0
