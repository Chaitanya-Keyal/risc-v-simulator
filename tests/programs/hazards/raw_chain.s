# Read-after-write chains between integer instructions. Each instruction
# consumes results produced 1, 2 or 3 instructions earlier, which a
# pipeline must forward (EX/MEM -> EX, MEM/WB -> EX) or get from the
# register file written in the same cycle. Writes to x0 must never be
# forwarded.
#
# t0..t6, s1: Fibonacci-style chain, each sum uses the previous two
# a0: doubled ten times by `add a0, a0, a0` (rd = rs1 = rs2)
# s2: a chain of mixed ALU ops on one register
# s3: reads x0 right after an instruction that "wrote" x0
#
# @expect t0=1 t1=2 t2=3 t3=5 t4=8 t5=13 t6=21 s1=34 s0=20
# @expect a0=1024 s2=0x2c s3=0 s4=7
# @rars yes

    .text
main:
    li   t0, 1
    addi t1, t0, 1          # needs t0 from the previous instruction
    add  t2, t1, t0         # t1 (distance 1) and t0 (distance 2)
    add  t3, t2, t1
    add  t4, t3, t2
    add  t5, t4, t3
    add  t6, t5, t4
    add  s1, t6, t5
    sub  s0, t6, t0         # 21 - 1

    li   a0, 1
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0
    add  a0, a0, a0         # 2^10

    li   s2, 3
    slli s2, s2, 4          # 48
    addi s2, s2, -4         # 44
    xori s2, s2, 0x0f       # 35 = 0x23
    andi s2, s2, 0x3e       # 0x22
    ori  s2, s2, 0x0c       # 0x2e
    srli s2, s2, 1          # 0x17
    sub  s2, s2, t0         # 0x16
    slli s2, s2, 1          # 0x2c

    addi zero, t6, 5        # discarded write to x0 ...
    add  s3, zero, zero     # ... must not be forwarded: 0
    addi s4, zero, 7        # x0 still reads as 0 one instruction later

    li   a7, 10
    ecall
