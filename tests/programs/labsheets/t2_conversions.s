# Lab sheet 5's t2_conversions.s, reconstructed from the sheet's description
# (Sections 3, 7 and 8) and its Section 9 figures: conversions between float
# and integer under every rounding mode, both statically (the rm operand) and
# through fcsr.frm (fsrmi/fsrm set it, an instruction with no rm operand uses
# it, frrm reads it back). It checks
#   - fcvt.w.s of 2.5, -2.5 and 3.5 under rne, rtz, rdn, rup, rmm:
#     2 2 2 3 3 / -2 -2 -3 -2 -3 / 4 3 3 4 4 (s1-s5, s6-s10, a1-a5); each
#     dynamic result is xor'ed with the static one, so s0 = 0 means they agree
#   - the 1 + 2^-24 tie in fadd.s: 1.0 (0x3f800000) under rne, rtz, rdn and
#     1.0000001 (0x3f800001) under rup and rmm (the last one via frm = rmm)
#   - integers too wide for a float, under every mode: 2^24 + 1 (fcvt.s.w) and
#     0xffffffff (fcvt.s.wu) round and raise NX
#   - saturation: -2.5 to unsigned gives 0, 2^32 and -2^32 give 0x7fffffff
#     and 0x80000000, and the NaN from 0/0 gives 0x7fffffff / 0xffffffff,
#     each raising NV only (3.5 to unsigned is in range: 4, NX); feq.s of
#     the NaN with itself is 0
#   - flags through frflags: NX after the static block (a0), NV | NX at the
#     end (s11, and the final fcsr 0x00000011: frm=0 flags: NV NX)
# The sheet's figures: 109 instructions; with the forwarding unit 113 cycles
# (109 + 4): there is no load-use pair, so nothing stalls, and no branch at
# all; single-cycle 109.
# The sheet also gives figures for the stall unit and a forwards count:
#   167 cycles, 54 stalls; 47 forwards.
# Those fit an earlier design, in which the stall unit also waited for a
# producer in WB and ecall did not read a7 and a0 through the hazard unit.
# The final reference does neither (its lab 5 sample tests in
# tests/reference/lab5_fp and the evaluator's sample.txt show it), so they
# are not checked here.
#
# @expect s0=0 s1=2 s2=2 s3=2 s4=3 s5=3 s6=-2 s7=-2 s8=-3 s9=-2 s10=-3
# @expect a1=4 a2=3 a3=3 a4=4 a5=4 a0=0x01 a6=4 s11=0x11
# @expect t1=4 t2=0 t4=0x7fffffff t5=0x80000000 t3=0 t6=0x7fffffff
# @expect t0=0xffffffff a7=10
# @expect-freg fs0=2.5 fs1=-2.5 fs2=3.5
# @expect-freg fs3=0x3f800000 fs4=0x3f800000 fs5=0x3f800000 fs6=0x3f800001
# @expect-freg fs7=0x3f800001
# @expect-freg fa0=0x4b800000 fa1=0x4b800000 fa2=0x4b800000 fa3=0x4b800001
# @expect-freg fa4=0x4b800001
# @expect-freg ft4=0x4f800000 ft5=0x4f7fffff ft6=0x4f7fffff ft7=0x4f800000
# @expect-freg ft8=0x4f800000 fs10=0xcf800000 ft2=0.0 ft3=nan
# @expect-fflags 0x11
# @expect-counters single-cycle cycles=109
# @expect-counters forward/2bit cycles=113 stalls=0 retired=109
# RARS 1.6 has no fsrmi, rounds fcvt.w.s ties away from zero under rne (2.5
# -> 3) and raises NX as well as NV for fcvt.wu.s of -2.5.
# @rars no

.data
vals:
    .float 2.5, 3.5, 1.0        # two of the test values, and 1.0
    .word  0x33800000           # 2^-24: 1.0 + 2^-24 is exactly halfway
    .word  16777217             # 2^24 + 1: needs 25 significant bits
.text
.globl main
main:
    # --- the operands: fs0 = 2.5, fs1 = -2.5, fs2 = 3.5 ------------------
    la       t0, vals
    flw      fs0, 0(t0)             # 2.5
    flw      fs2, 4(t0)             # 3.5
    fneg.s   fs1, fs0               # -2.5

    # --- 1. static rounding modes: the rm operand picks the mode ---------
    fcvt.w.s a1, fs2, rne           # 3.5 -> 4 (tie: to the even 4, not 3)
    fcvt.w.s s1, fs0, rne           # 2.5 -> 2 (tie: to the even 2)
    fcvt.w.s s2, fs0, rtz           #        2
    fcvt.w.s s3, fs0, rdn           #        2
    fcvt.w.s s4, fs0, rup           #        3
    fcvt.w.s s5, fs0, rmm           #        3 (tie: away from zero)
    fcvt.w.s s6, fs1, rne           # -2.5 -> -2
    fcvt.w.s s7, fs1, rtz           #         -2
    fcvt.w.s s8, fs1, rdn           #         -3
    fcvt.w.s s9, fs1, rup           #         -2
    fcvt.w.s s10, fs1, rmm          #         -3
    fcvt.w.s a2, fs2, rtz           # 3.5 -> 3
    fcvt.w.s a3, fs2, rdn           #        3
    fcvt.w.s a4, fs2, rup           #        4
    fcvt.w.s a5, fs2, rmm           #        4
    frflags  a0                     # every one was inexact: NX

    # --- 2. dynamic rounding: set fcsr.frm, convert with no rm operand ----
    # Each dyn result is xor'ed with the static one for the same mode and
    # the differences or'ed into s0 (and s11), which must stay 0.
    fsrmi    0                      # frm = rne
    fcvt.w.s t1, fs0
    fcvt.w.s t4, fs2
    xor      t1, t1, s1
    xor      t4, t4, a1
    fcvt.w.s t2, fs1
    or       s0, s0, t4
    xor      t2, t2, s6
    or       s0, s0, t1
    or       s11, s11, t2

    fsrmi    1                      # frm = rtz
    fcvt.w.s t1, fs0
    fcvt.w.s t4, fs2
    xor      t1, t1, s2
    xor      t4, t4, a2
    fcvt.w.s t2, fs1
    or       s0, s0, t4
    xor      t2, t2, s7
    or       s0, s0, t1
    or       s11, s11, t2

    fsrmi    2                      # frm = rdn
    fcvt.w.s t1, fs0
    fcvt.w.s t4, fs2
    xor      t1, t1, s3
    xor      t4, t4, a3
    fcvt.w.s t2, fs1
    or       s0, s0, t4
    xor      t2, t2, s8
    or       s0, s0, t1
    or       s11, s11, t2

    fsrmi    3                      # frm = rup
    fcvt.w.s t1, fs0
    fcvt.w.s t4, fs2
    xor      t1, t1, s4
    xor      t4, t4, a4
    fcvt.w.s t2, fs1
    or       s0, s0, t4
    xor      t2, t2, s9
    or       s0, s0, t1
    or       s11, s11, t2

    addi t3, zero, 4
    fsrm     t3                     # frm = rmm, set from a register this time
    fcvt.w.s t1, fs0
    fcvt.w.s t4, fs2
    xor      t1, t1, s5
    xor      t4, t4, a5
    fcvt.w.s t2, fs1
    or       s0, s0, t4
    xor      t2, t2, s10
    or       s0, s0, t1
    or       s11, s11, t2
    frrm     a6                     # reads back 4
    or       s0, s0, s11            # s0 = 0: dyn agreed with static

    # --- 3. the 1 + 2^-24 tie in fadd.s ----------------------------------
    flw      ft0, 8(t0)             # 1.0
    flw      ft1, 12(t0)            # 2^-24
    fsflags  zero
    fadd.s   fs3, ft0, ft1, rne     # 1.0        (tie: to the even 1.0)
    fadd.s   fs4, ft0, ft1, rtz     # 1.0
    fadd.s   fs5, ft0, ft1, rdn     # 1.0
    fadd.s   fs6, ft0, ft1, rup     # 1.0000001
    fadd.s   fs7, ft0, ft1          # dyn, frm still rmm: 1.0000001
    fsrmi    0                      # back to rne

    # --- 4. integer -> float: 2^24 + 1 and 2^32 - 1 do not fit -----------
    lw       t2, 16(t0)             # 16777217
    addi t3, zero, -1               # 0xffffffff
    fcvt.s.w fa0, t2, rne           # 16777216 (tie: to even)
    fcvt.s.wu ft4, t3, rne          # 4294967296 = 2^32
    fcvt.s.w fa1, t2, rtz           # 16777216
    fcvt.s.w fa2, t2, rdn           # 16777216
    fcvt.s.w fa3, t2, rup           # 16777218
    fcvt.s.w fa4, t2, rmm           # 16777218 (tie: away from zero)
    fcvt.s.wu ft5, t3, rtz          # 4294967040, the largest float below
    fcvt.s.wu ft6, t3, rdn          # 4294967040
    fcvt.s.wu ft7, t3, rup          # 2^32
    fcvt.s.wu ft8, t3, rmm          # 2^32

    # --- 5. float -> integer out of range: saturate and raise NV ---------
    fsflags  zero
    fcvt.wu.s t1, fs2               # 3.5 -> 4, in range: NX only
    fneg.s   fs10, ft4              # -2^32
    fcvt.w.s t4, ft4                # 2^32 -> 0x7fffffff, NV
    fcvt.w.s t5, fs10               # -2^32 -> 0x80000000, NV
    fmv.w.x  ft2, zero              # +0.0
    fcvt.wu.s t2, fs1               # -2.5 -> 0, clipped: NV (not NX)
    fdiv.s   ft3, ft2, ft2          # 0/0 = canonical NaN, NV
    feq.s    t3, ft3, ft3           # NaN != NaN: 0
    fcvt.w.s t6, ft3                # NaN -> 0x7fffffff, NV
    fcvt.wu.s t0, ft3               # NaN -> 0xffffffff, NV
    frflags  s11                    # NV | NX

    addi a7, zero, 10
    ecall
