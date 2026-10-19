# RV32M divides. div/rem round toward zero, so the remainder takes the sign
# of the dividend. divu/remu treat both operands as unsigned.
#
# @expect s0=6 s1=2 s2=-6 s3=-2 s4=-6 s5=2 s6=6 s7=-2
# @expect a0=0x7fffffff a1=5 a2=0x5555554e a3=2 a4=7 a5=0
# @rars yes

    .text
main:
    li   t0, 20
    li   t1, 3
    li   t2, -20
    li   t3, -3
    div  s0, t0, t1         #  20 /  3 =  6
    rem  s1, t0, t1         #  20 %  3 =  2
    div  s2, t2, t1         # -20 /  3 = -6 (not -7)
    rem  s3, t2, t1         # -20 %  3 = -2
    div  s4, t0, t3         #  20 / -3 = -6
    rem  s5, t0, t3         #  20 % -3 =  2
    div  s6, t2, t3         # -20 / -3 =  6
    rem  s7, t2, t3         # -20 % -3 = -2

    li   t4, 0xfffffffe
    li   t5, 2
    divu a0, t4, t5         # 4294967294 / 2
    li   t4, -1
    li   t5, 10
    remu a1, t4, t5         # 4294967295 % 10 = 5
    divu a2, t2, t1         # 4294967276 / 3 = 1431655758
    remu a3, t2, t1         # 4294967276 % 3 = 2
    li   t4, 49
    li   t5, 7
    divu a4, t4, t5
    remu a5, t4, t5

    li   a7, 10
    ecall
