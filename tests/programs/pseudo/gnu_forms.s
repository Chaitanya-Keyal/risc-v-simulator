# GNU-assembler forms of pseudo-instructions that RARS spells differently
# or lacks (hence @rars no):
#   jr offset(rs)   = jalr x0, offset(rs)     jalr offset(rs) = jalr ra, ...
#   fence pred, succ with the letters i, o, r, w; fence alone = iorw, iorw
#   fence.tso; csrw/csrs/csrc csr, rs (csr/gnu_order.s has more)
# The fences are no-ops here, so only their encodings (encodings.s) and
# the fact that they run show anything.
#
#   s0: add100 entered 4 bytes in skips its +100 -> 1
#   s1: jr 4(t1) skips the first instruction at landing -> 7
#
# @expect s0=1 s1=7 s2=1 s3=1
# @rars no

    .text
main:
    li   s0, 0
    la   t0, add100
    jalr 4(t0)              # links ra, so add100 returns here
    la   t1, landing
    jr   4(t1)
    li   s1, 99             # skipped
landing:
    addi s1, zero, 99       # skipped
    addi s1, zero, 7
    fence
    fence rw, rw
    fence iorw, ow
    fence.tso
    fence.i
    li   t2, 1
    csrw frm, t2            # GNU order
    csrr s2, frm
    csrw t2, frm            # RARS order: the same instruction
    frrm s3

    li   a7, 10
    ecall

add100:
    addi s0, s0, 100
    addi s0, s0, 1
    ret
