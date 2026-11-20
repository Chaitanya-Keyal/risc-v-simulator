# Misaligned loads and stores. Memory is accessed byte by byte, so a
# halfword or word may start at any address. The data follows the code,
# which is a whole number of words, so `data` is word-aligned and the
# offsets below are the misalignments.
#
# Bytes at data+0..7: 11 22 33 44 55 66 77 88
#
# @expect s0=0x55443322 s1=0x5544 s2=0xffff8877 s3=0x66aa9933 s4=0x8877
# RARS traps on a misaligned access (and rejects li with a label).
# @rars no

    .text
main:
    li   t0, data
    lw   s0, 1(t0)          # bytes 1..4: 22 33 44 55
    lhu  s1, 3(t0)          # bytes 3..4: 44 55
    lh   s2, 6(t0)          # bytes 6..7: 77 88, sign-extended
    li   t1, 0xaa99
    sh   t1, 3(t0)          # bytes 3..4 become 99 aa
    lw   s3, 2(t0)          # bytes 2..5: 33 99 aa 66
    lhu  s4, 6(t0)          # untouched: 77 88
    li   a7, 10
    ecall

data:
    .word 0x44332211, 0x88776655
