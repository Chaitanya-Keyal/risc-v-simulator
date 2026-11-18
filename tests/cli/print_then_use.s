# For tests/check_cli.py: an instruction that reads a0 right after a print
# ecall does not wait for it (a print writes no register), so with
# forwarding this program has no stall at all. After a read-int ecall it
# would wait, since that ecall writes a0 in WB.
.text
main:
    addi a0, zero, 5
    addi a7, zero, 1
    nop
    nop
    ecall               # print 5: writes nothing
    addi a0, a0, 1      # reads a0 right after: no reason to wait
    addi a7, zero, 10
    ecall
