#!/usr/bin/env python3
"""Checks the floating-point instructions (RV32F) of ./rvsim against exact arithmetic.

The expected results do not come from the simulator and not from the host's
floating point either. Every operand is turned into an exact rational
number (fractions.Fraction), the operation is carried out exactly, and the
exact result is rounded once, by the rules of IEEE 754 and of the F chapter
of the RISC-V manual: five rounding modes, tininess detected after
rounding, the canonical NaN, the RISC-V rules for fmin/fmax and for
conversions that do not fit. Square roots use math.isqrt and a sticky bit.

For every instruction there is a set of operands: directed ones (zeros,
infinities, NaNs, the ends of the subnormal and normal ranges and their
neighbours, exact ties, results one ulp around the overflow and underflow
thresholds, cancellations) and seeded random ones built to be hard (close
exponents, products and quotients next to a tie, addends far below a
product, results in the subnormal range).

The vectors go into assembly programs as tables of operands and expected
results. A program runs every vector under every rounding mode, once with
the mode in the instruction (while frm holds another mode) and once with
no mode in the instruction and frm set by fsrmi, clears the flags before
each one and compares the result and the flags with the table. Whatever
differs is counted in a register and printed by the program, so that every
mismatch can be listed with its operands. The programs run on the
single-cycle model and, for every fourth vector, on the pipeline with the
forwarding and the stalling hazard unit.

Usage: python3 tests/check_fp.py [-v] [--seed N] [--count N] [--keep DIR] [--inject N]

The exit code is 0 if every result matches, 1 if not, 2 if nothing ran.
"""

from __future__ import annotations

import argparse
import itertools
import os
import random
import sys
import tempfile
import time
from collections.abc import Callable
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from fractions import Fraction
from math import isqrt
from pathlib import Path

import simlib

# ---------------------------------------------------------------------------
# Single precision, rounding modes, exception flags
# ---------------------------------------------------------------------------

RNE, RTZ, RDN, RUP, RMM = range(5)  # the encodings of frm
MODES = ("rne", "rtz", "rdn", "rup", "rmm")

NV, DZ, OF, UF, NX = 0x10, 0x08, 0x04, 0x02, 0x01  # the bits of fflags
FLAG_NAMES = ((NV, "NV"), (DZ, "DZ"), (OF, "OF"), (UF, "UF"), (NX, "NX"))

MASK32 = 0xFFFFFFFF
SIGN = 0x80000000
MAGNITUDE = 0x7FFFFFFF
INF = 0x7F800000  # +infinity; also the mask of the exponent field
QUIET = 0x00400000  # the most significant fraction bit tells a quiet NaN
QNAN = 0x7FC00000  # the canonical NaN
FLT_MAX = 0x7F7FFFFF
FLT_MIN = 0x00800000  # the smallest normal number, 2**-126
ONE = 0x3F800000


def is_nan(x: int) -> bool:
    return x & MAGNITUDE > INF


def is_snan(x: int) -> bool:
    return is_nan(x) and not x & QUIET


def is_inf(x: int) -> bool:
    return x & MAGNITUDE == INF


def is_zero(x: int) -> bool:
    return x & MAGNITUDE == 0


def pow2(e: int) -> Fraction:
    return Fraction(1 << e) if e >= 0 else Fraction(1, 1 << -e)


def value(x: int) -> Fraction:
    """The exact value of a finite float."""
    exponent, fraction = x >> 23 & 0xFF, x & 0x7FFFFF
    if exponent == 0:  # zero or subnormal: no hidden bit
        magnitude = fraction * pow2(-149)
    else:
        magnitude = (fraction | 0x800000) * pow2(exponent - 150)
    return -magnitude if x & SIGN else magnitude


def ilog2(num: int, den: int) -> int:
    """The e with 2**e <= num/den < 2**(e+1), for positive integers."""
    e = num.bit_length() - den.bit_length()
    below = num < den << e if e >= 0 else num << -e < den
    return e - 1 if below else e


def round_ratio(negative: bool, num: int, den: int, rm: int) -> tuple[int, bool]:
    """Rounds the magnitude num/den of a number to an integer in mode rm.

    Returns the integer and whether the rounding was inexact. The sign
    matters to the two directed modes only."""
    quotient, rest = divmod(num, den)
    if rest == 0:
        return quotient, False
    if rm == RNE:  # to nearest, ties to even
        up = 2 * rest > den or (2 * rest == den and quotient & 1 == 1)
    elif rm == RMM:  # to nearest, ties away from zero
        up = 2 * rest >= den
    elif rm == RTZ:
        up = False
    elif rm == RDN:
        up = negative
    else:  # RUP
        up = not negative
    return quotient + up, True


def round_scaled(negative: bool, num: int, den: int, quantum: int, rm: int) -> tuple[int, bool]:
    """round_ratio of (num/den) / 2**quantum."""
    if quantum >= 0:
        return round_ratio(negative, num, den << quantum, rm)
    return round_ratio(negative, num << -quantum, den, rm)


def round_float(v: Fraction, rm: int) -> tuple[int, int]:
    """Rounds an exact non-zero value to single precision: (bits, flags).

    IEEE 754-2008 section 4.3 (rounding), 7.4 (overflow) and 7.5 (underflow,
    with tininess detected after rounding, as RISC-V does)."""
    negative = v.numerator < 0
    num, den = abs(v.numerator), v.denominator
    sign = SIGN if negative else 0
    e = ilog2(num, den)  # 2**e <= |v| < 2**(e+1)

    # The result is a multiple of 2**quantum: 24 significant bits, but
    # nothing finer than the subnormal spacing 2**-149.
    quantum = max(e, -126) - 23
    multiple, inexact = round_scaled(negative, num, den, quantum, rm)
    # Fields of multiple * 2**quantum. A normal number has the exponent
    # field quantum + 150 and the fraction multiple - 2**23; a subnormal
    # one (quantum == -149, multiple < 2**23) is the multiple itself. The
    # sum below is both, and a carry out of the fraction (multiple ==
    # 2**24, or a subnormal rounded up to 2**23) lands in the exponent.
    bits = ((quantum + 149) << 23) + multiple

    if bits >= INF:
        # Overflow: rounded with an unbounded exponent, the result is
        # larger than FLT_MAX. Each mode goes to infinity or stays at
        # FLT_MAX, whichever lies in its direction.
        to_infinity = rm in (RNE, RMM) or rm == (RDN if negative else RUP)
        return sign | (INF if to_infinity else FLT_MAX), OF | NX

    flags = NX if inexact else 0
    if inexact and e < -126:
        # Underflow needs an inexact result that is tiny: rounded to 24
        # bits as if the exponent were unbounded it is still below 2**-126.
        # From 2**-127 on, that rounding can carry up to 2**-126.
        tiny = True
        if e == -127:
            unbounded, _ = round_scaled(negative, num, den, e - 23, rm)
            tiny = unbounded < 1 << 24
        if tiny:
            flags |= UF
    return sign | bits, flags


def nearest(v: Fraction) -> int:
    """The float nearest to an exact value (used to build operands)."""
    return round_float(v, RNE)[0] if v else 0


def make(mantissa: int, exponent: int, negative: int = 0) -> int:
    """The float +-mantissa * 2**exponent, which must be exact."""
    bits, flags = round_float(mantissa * pow2(exponent), RNE)
    if flags:
        raise ValueError(f"{mantissa} * 2**{exponent} is not a float")
    return bits | SIGN if negative else bits


# ---------------------------------------------------------------------------
# The instructions, from the specification
# ---------------------------------------------------------------------------
# Every model takes the operand bit patterns and a rounding mode and returns
# (result bits, flags). References: "F" is the chapter "F" Standard Extension
# for Single-Precision Floating-Point of the RISC-V unprivileged manual,
# "IEEE" is IEEE 754-2008.


def nan_flags(*operands: int) -> int:
    """A NaN result: the canonical NaN (F, NaN generation and propagation);
    invalid only if an operand is a signalling NaN (IEEE 6.2)."""
    return NV if any(is_snan(x) for x in operands) else 0


def fadd(a: int, b: int, rm: int) -> tuple[int, int]:
    if is_nan(a) or is_nan(b):
        return QNAN, nan_flags(a, b)
    if is_inf(a) or is_inf(b):
        if is_inf(a) and is_inf(b) and a != b:
            return QNAN, NV  # inf - inf (IEEE 7.2)
        return (a if is_inf(a) else b), 0
    total = value(a) + value(b)
    if total == 0:
        # IEEE 6.3: x + x keeps the sign of x; a zero sum of operands with
        # opposite signs is +0, except -0 when rounding down.
        if (a ^ b) & SIGN:
            return (SIGN if rm == RDN else 0), 0
        return a & SIGN, 0
    return round_float(total, rm)


def fsub(a: int, b: int, rm: int) -> tuple[int, int]:
    return fadd(a, b ^ SIGN, rm)


def fmul(a: int, b: int, rm: int) -> tuple[int, int]:
    if is_nan(a) or is_nan(b):
        return QNAN, nan_flags(a, b)
    sign = (a ^ b) & SIGN
    if is_inf(a) or is_inf(b):
        if is_zero(a) or is_zero(b):
            return QNAN, NV  # 0 * inf
        return sign | INF, 0
    product = value(a) * value(b)
    if product == 0:
        return sign, 0
    return round_float(product, rm)


def fdiv(a: int, b: int, rm: int) -> tuple[int, int]:
    if is_nan(a) or is_nan(b):
        return QNAN, nan_flags(a, b)
    sign = (a ^ b) & SIGN
    if is_inf(a):
        if is_inf(b):
            return QNAN, NV  # inf / inf
        return sign | INF, 0
    if is_inf(b):
        return sign, 0
    if is_zero(b):
        if is_zero(a):
            return QNAN, NV  # 0 / 0
        return sign | INF, DZ  # finite non-zero / 0 (IEEE 7.3)
    if is_zero(a):
        return sign, 0
    return round_float(value(a) / value(b), rm)


def fsqrt(a: int, rm: int) -> tuple[int, int]:
    if is_nan(a):
        return QNAN, nan_flags(a)
    if is_zero(a):
        return a, 0  # sqrt(-0) is -0 (IEEE 5.4.1)
    if a & SIGN:
        return QNAN, NV
    if is_inf(a):
        return a, 0
    # sqrt(n/d) = sqrt(n*d) / d. With root = floor(sqrt(n*d) * 2**32) the
    # exact root lies in [root, root + 1) / (d * 2**32). root has more than
    # 32 bits, so the floats and the ties between them are integers on that
    # scale: unless the root is exact, root + 1/2 rounds exactly like it.
    v = value(a)
    square = v.numerator * v.denominator << 64
    root = isqrt(square)
    sticky = 0 if root * root == square else 1
    return round_float(Fraction(2 * root + sticky, v.denominator << 33), rm)


def fmadd(a: int, b: int, c: int, rm: int) -> tuple[int, int]:
    """a * b + c with one rounding (IEEE 5.4.1 fusedMultiplyAdd)."""
    # F: invalid for inf * 0 even when the addend is a quiet NaN.
    undefined = (is_inf(a) and is_zero(b)) or (is_zero(a) and is_inf(b))
    if undefined or is_nan(a) or is_nan(b) or is_nan(c):
        return QNAN, NV if undefined else nan_flags(a, b, c)
    sign = (a ^ b) & SIGN  # of the product
    if is_inf(a) or is_inf(b):
        if is_inf(c) and c & SIGN != sign:
            return QNAN, NV  # inf - inf
        return sign | INF, 0
    if is_inf(c):
        return c, 0
    product = value(a) * value(b)
    total = product + value(c)
    if total == 0:
        # IEEE 6.3: the sign of an exact zero follows the rules of a sum,
        # of the exact product (a zero with the sign above, or -c) and c.
        if product == 0 and c & SIGN == sign:
            return sign, 0
        return (SIGN if rm == RDN else 0), 0
    return round_float(total, rm)


# F: fmsub is a*b - c, fnmsub is -(a*b) + c, fnmadd is -(a*b) - c. It is the
# product that is negated, not the rounded sum: the two differ in the
# directed modes and in the sign of an exact zero.
def fmsub(a: int, b: int, c: int, rm: int) -> tuple[int, int]:
    return fmadd(a, b, c ^ SIGN, rm)


def fnmsub(a: int, b: int, c: int, rm: int) -> tuple[int, int]:
    return fmadd(a ^ SIGN, b, c, rm)


def fnmadd(a: int, b: int, c: int, rm: int) -> tuple[int, int]:
    return fmadd(a ^ SIGN, b, c ^ SIGN, rm)


def ordered(x: int) -> Fraction:
    """The exact value of a number that is not a NaN, with the infinities
    placed beyond every float."""
    if is_inf(x):
        return -pow2(128) if x & SIGN else pow2(128)
    return value(x)


def min_max(a: int, b: int, want_max: bool) -> tuple[int, int]:
    """F: minimumNumber/maximumNumber of IEEE 754-2019. A NaN operand loses
    against a number, two NaNs give the canonical NaN, -0 is below +0, and a
    signalling NaN raises invalid even when the result is a number."""
    flags = nan_flags(a, b)
    if is_nan(a) or is_nan(b):
        if is_nan(a) and is_nan(b):
            return QNAN, flags
        return (b if is_nan(a) else a), flags
    key_a = (ordered(a), 0 if a & SIGN else 1)
    key_b = (ordered(b), 0 if b & SIGN else 1)
    if key_a == key_b:
        return a, flags
    return (a if (key_a > key_b) == want_max else b), flags


def fmin(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    return min_max(a, b, False)


def fmax(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    return min_max(a, b, True)


# F: the sign-injection instructions copy bits: no flags, and a NaN is not
# made canonical.
def fsgnj(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    return a & MAGNITUDE | b & SIGN, 0


def fsgnjn(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    return a & MAGNITUDE | ~b & SIGN, 0


def fsgnjx(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    return a ^ b & SIGN, 0


# F: feq is a quiet comparison (invalid for a signalling NaN only), flt and
# fle are signalling ones (invalid for any NaN). With a NaN the result is 0.
def feq(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    if is_nan(a) or is_nan(b):
        return 0, nan_flags(a, b)
    return int(ordered(a) == ordered(b)), 0


def flt(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    if is_nan(a) or is_nan(b):
        return 0, NV
    return int(ordered(a) < ordered(b)), 0


def fle(a: int, b: int, _rm: int = RNE) -> tuple[int, int]:
    if is_nan(a) or is_nan(b):
        return 0, NV
    return int(ordered(a) <= ordered(b)), 0


def fclass(a: int, _rm: int = RNE) -> tuple[int, int]:
    """F: one bit of ten. 0 -inf, 1 negative normal, 2 negative subnormal,
    3 -0, 4 +0, 5 positive subnormal, 6 positive normal, 7 +inf,
    8 signalling NaN, 9 quiet NaN."""
    negative, exponent, fraction = a >> 31, a >> 23 & 0xFF, a & 0x7FFFFF
    if exponent == 0xFF and fraction:
        bit = 9 if fraction & QUIET else 8
    elif exponent == 0xFF:
        bit = 0 if negative else 7
    elif exponent == 0 and fraction:
        bit = 2 if negative else 5
    elif exponent == 0:
        bit = 3 if negative else 4
    else:
        bit = 1 if negative else 6
    return 1 << bit, 0


def move(a: int, _rm: int = RNE) -> tuple[int, int]:
    """fmv.x.w and fmv.w.x copy the 32 bits."""
    return a, 0


def to_integer(a: int, rm: int, lowest: int, highest: int) -> tuple[int, int]:
    """F: the float is rounded to an integer in mode rm. If that integer is
    out of range the result is the nearest limit and the only flag is
    invalid; a NaN counts as the highest value, an infinity as the limit on
    its side. Otherwise inexact tells whether the rounding changed the value
    (so a negative value that rounds to zero is a valid fcvt.wu.s)."""
    if is_nan(a):
        return highest & MASK32, NV
    if is_inf(a):
        return (lowest if a & SIGN else highest) & MASK32, NV
    v = value(a)
    magnitude, inexact = round_ratio(v < 0, abs(v.numerator), v.denominator, rm)
    integer = -magnitude if v < 0 else magnitude
    if integer < lowest:
        return lowest & MASK32, NV
    if integer > highest:
        return highest & MASK32, NV
    return integer & MASK32, NX if inexact else 0


def fcvt_w_s(a: int, rm: int) -> tuple[int, int]:
    return to_integer(a, rm, -(1 << 31), (1 << 31) - 1)


def fcvt_wu_s(a: int, rm: int) -> tuple[int, int]:
    return to_integer(a, rm, 0, (1 << 32) - 1)


def fcvt_s_wu(x: int, rm: int) -> tuple[int, int]:
    return round_float(Fraction(x), rm) if x else (0, 0)


def fcvt_s_w(x: int, rm: int) -> tuple[int, int]:
    integer = x - (1 << 32) if x & SIGN else x
    return round_float(Fraction(integer), rm) if integer else (0, 0)


# ---------------------------------------------------------------------------
# Operands
# ---------------------------------------------------------------------------

HALF_ULP_OF_MAX = 0x73000000  # 2**103: FLT_MAX plus this is the tie with 2**128

POSITIVE_SPECIALS = (
    0x00000000,  # 0
    0x00000001,  # the smallest subnormal, 2**-149
    0x00000002,
    0x00000003,
    0x00400000,  # 2**-127
    0x007FFFFE,
    0x007FFFFF,  # the largest subnormal
    0x00800000,  # FLT_MIN, 2**-126
    0x00800001,
    0x00FFFFFF,
    0x01000000,  # 2**-125
    0x1A800000,  # 2**-74, the square root of 2**-148
    0x33000000,  # 2**-25
    0x33800000,  # 2**-24, half an ulp of 1
    0x34000000,  # 2**-23, an ulp of 1
    0x3EFFFFFF,
    0x3F000000,  # 0.5
    0x3F000001,
    0x3F7FFFFF,  # the float below 1
    0x3F800000,  # 1
    0x3F800001,  # the float above 1
    0x3FC00000,  # 1.5
    0x3FFFFFFF,
    0x40000000,  # 2
    0x40200000,  # 2.5
    0x40400000,  # 3
    0x4B000000,  # 2**23
    0x4B7FFFFF,  # 2**24 - 1
    0x4B800000,  # 2**24
    0x4B800001,  # 2**24 + 2
    0x4EFFFFFF,  # 2**31 - 128
    0x4F000000,  # 2**31
    0x4F000001,
    0x4F7FFFFF,  # 2**32 - 256
    0x4F800000,  # 2**32
    0x5F800000,  # 2**64
    0x7F000000,  # 2**127
    0x7F7FFFFE,
    0x7F7FFFFF,  # FLT_MAX
    0x7F800000,  # infinity
)
NANS = (
    0x7FC00000,  # the canonical NaN
    0x7FC00001,  # quiet, with a payload
    0x7FFFFFFF,
    0xFFC00000,  # quiet, negative
    0xFFE12345,
    0x7F800001,  # signalling
    0x7FA00000,
    0x7FBFFFFF,
    0xFF800001,  # signalling, negative
    0xFFA54321,
)
SPECIALS = (*POSITIVE_SPECIALS, *(x | SIGN for x in POSITIVE_SPECIALS), *NANS)

# The values every pair of which is tried by the two-operand instructions.
CORE = (
    *(
        sign | x
        for x in (0, 1, 0x007FFFFF, FLT_MIN, ONE, ONE + 1, 0x40400000, FLT_MAX, INF)
        for sign in (0, SIGN)
    ),
    0x7FC00000,
    0xFFC00001,
    0x7F800001,
    0xFFBFFFFF,
)
# ... and every triple of which by the fused ones.
FUSED_CORE = (0, SIGN, ONE, ONE | SIGN, INF, INF | SIGN, FLT_MAX, 1, 0x7FC00000, 0x7F800001)

EDGE_FRACTIONS = (0, 1, 2, 0x7FFFFF, 0x7FFFFE, 0x400000, 0x400001, 0x3FFFFF, 0x555555, 0x2AAAAA)

# Exact values where the behaviour of a result changes. Products, quotients
# and fused sums are placed within an ulp or so of them.
THRESHOLDS = (
    pow2(128) - pow2(103),  # the tie between FLT_MAX and 2**128: overflow starts here (rne, rmm)
    pow2(128),  # overflow in every mode
    pow2(128) - pow2(104),  # FLT_MAX
    pow2(-126),  # FLT_MIN
    pow2(-126) - pow2(-151),  # below FLT_MIN, but FLT_MIN once rounded to 24 bits: not tiny
    pow2(-126) - pow2(-150),  # tiny, and a tie between FLT_MIN and the largest subnormal
    pow2(-149),  # the smallest subnormal
    3 * pow2(-150),  # a tie between the two smallest subnormals
    pow2(-150),  # a tie between zero and the smallest subnormal
    Fraction(1),
)


class Source:
    """Seeded random building blocks of operands."""

    def __init__(self, seed: str) -> None:
        rng = random.Random(seed)
        self._getrandbits = rng.getrandbits
        self.below = rng.randrange  # below(n), or below(lo, hi) with hi excluded
        self.choice = rng.choice

    def bits(self, width: int) -> int:
        return self._getrandbits(width) if width else 0

    def sign(self) -> int:
        return self.bits(1) << 31

    def swap(self, a: int, b: int) -> tuple[int, int]:
        return (b, a) if self.bits(1) else (a, b)

    def fraction(self) -> int:
        """23 fraction bits: uniform, or ending in a run of zeros or of
        ones, or one of a few patterns."""
        kind = self.below(4)
        if kind == 0:
            return self.bits(23)
        if kind == 1:
            return self.bits(23) & -(1 << self.below(24))
        if kind == 2:
            return self.bits(23) | ((1 << self.below(24)) - 1)
        return self.choice(EDGE_FRACTIONS)

    def finite(self, lowest: int = 1, highest: int = 254) -> int:
        """A float with an exponent field in lowest..highest (0: subnormal)."""
        return self.sign() | self.below(lowest, highest + 1) << 23 | self.fraction()

    def special(self) -> int:
        return self.choice(SPECIALS)

    def odd(self, width: int) -> int:
        """An odd integer of exactly `width` bits."""
        return self.bits(width) | 1 | 1 << (width - 1)

    def placed(self, mantissa: int, exponent: int) -> int:
        """+-mantissa scaled so that its leading bit is worth 2**exponent."""
        return make(mantissa, exponent - mantissa.bit_length() + 1, self.bits(1))

    def sparse(self) -> int:
        """A float with at most 12 significant bits: the sums and products
        of such are often exact."""
        return self.placed(self.odd(self.below(1, 13)), self.below(-40, 41))

    def exponents(self, total: int, difference: bool = False) -> tuple[int, int]:
        """Exponents (x, y) of two normal numbers with x + y == total, or
        with x - y == total."""
        if difference:
            x = self.below(max(-126, total - 126), min(127, total + 127) + 1)
            return x, x - total
        x = self.below(max(-126, total - 127), min(127, total + 126) + 1)
        return x, total - x

    def result_exponent(self) -> int:
        """Where a result should land: anywhere, but often at an end of the
        exponent range."""
        zone = self.below(10)
        if zone < 4:
            return self.below(-100, 101)
        if zone < 6:
            return self.below(124, 130)  # around the overflow threshold
        if zone < 8:
            return self.below(-130, -123)  # around FLT_MIN
        return self.below(-153, -126)  # subnormal, or below the smallest one

    def lost_bits(self, lost: int) -> int:
        """`lost` low bits that are to be rounded off: mostly exactly one
        half, or next to it."""
        half = 1 << (lost - 1)
        low = self.choice((half, half, half, half - 1, half + 1, self.bits(lost)))
        return low & ((1 << lost) - 1)

    def near_threshold(self) -> Fraction:
        """A value within an ulp of one of THRESHOLDS."""
        return self.choice(THRESHOLDS) * (1 + Fraction(self.below(-8, 9), 1 << 26))


def neighbour(x: int, steps: int) -> int:
    """The float `steps` floats away from x in magnitude (clamped to the
    non-zero finite ones)."""
    return x & SIGN | max(1, min(FLT_MAX, (x & MAGNITUDE) + steps))


# --- two operands, any instruction ---


def with_special(s: Source) -> tuple[int, int]:
    return s.swap(s.special(), s.finite())


def two_specials(s: Source) -> tuple[int, int]:
    return s.special(), s.special()


def two_sparse(s: Source) -> tuple[int, int]:
    return s.sparse(), s.sparse()


def two_random(s: Source) -> tuple[int, int]:
    return s.bits(32), s.bits(32)


def two_finite(s: Source) -> tuple[int, int]:
    """Exponents far enough from the ends that a product or quotient is normal."""
    return s.finite(64, 190), s.finite(64, 190)


# --- a + b (fsub gets -b) ---


def add_near(s: Source) -> tuple[int, int]:
    """Exponents up to 27 apart: the smaller operand is partly or wholly
    rounded off."""
    a = s.finite()
    exponent = min(254, max(0, (a >> 23 & 0xFF) - s.below(-3, 28)))
    return s.swap(a, s.sign() | exponent << 23 | s.fraction())


def add_tie(s: Source) -> tuple[int, int]:
    """b is an odd multiple of half an ulp of a, or the float next to that."""
    a = s.finite(26, 254)
    half_ulp = (a >> 23 & 0xFF) - 127 - 24
    b = make(s.choice((1, 1, 1, 3, 5, 7)), half_ulp) + s.choice((0, 0, 0, -1, 1))
    return s.swap(a, s.sign() | b)


def add_cancel(s: Source) -> tuple[int, int]:
    """b is -a or a float close to -a: an exact difference, often zero."""
    a = s.finite()
    return a, neighbour(a ^ SIGN, s.choice((0, 0, 0, 1, -1, 2, -2, s.below(-99, 100))))


def add_overflow(s: Source) -> tuple[int, int]:
    """FLT_MAX or a float next to it, plus about half an ulp of it."""
    sign = s.sign()
    a = sign | FLT_MAX - s.choice((0, 0, 0, 1, 2, s.bits(4)))
    b = s.choice(
        (
            HALF_ULP_OF_MAX,
            HALF_ULP_OF_MAX - 1,
            HALF_ULP_OF_MAX + 1,
            0x72800000,  # 2**102
            0x73800000,  # 2**104
            s.below(0x70000000, INF),
        )
    )
    return s.swap(a, (sign if s.below(8) else sign ^ SIGN) | b)


def add_small(s: Source) -> tuple[int, int]:
    """Subnormal numbers and the smallest normal ones: every sum is exact."""
    return s.finite(0, 3), s.finite(0, 3)


def add_far(s: Source) -> tuple[int, int]:
    """Exponents 25 or more apart: the smaller operand only makes the
    result inexact."""
    a = s.finite(30, 254)
    exponent = max(0, (a >> 23 & 0xFF) - s.below(25, 200))
    return s.swap(a, s.sign() | exponent << 23 | s.fraction())


def add_directed() -> list[tuple[int, int]]:
    p24, p25 = make(1, -24), make(1, -25)
    extra = [
        (FLT_MAX, HALF_ULP_OF_MAX),  # the tie between FLT_MAX and 2**128
        (FLT_MAX, HALF_ULP_OF_MAX - 1),
        (FLT_MAX, HALF_ULP_OF_MAX + 1),
        (FLT_MAX, 0x73800000),  # exactly 2**128
        (FLT_MAX, FLT_MAX),
        (0x7F000000, 0x7F000000),  # 2**127 + 2**127
        (0x7F000000, 0x7EFFFFFF),  # 2**128 - 2**103, the tie again
        (FLT_MAX, make(1, 80)),
        (FLT_MAX, 1),
        (ONE, p24),  # a tie, the even neighbour is below
        (ONE + 1, p24),  # a tie, the even neighbour is above
        (ONE, p24 + 1),
        (ONE, p24 - 1),
        (ONE, p25 | SIGN),  # a tie below 1, where the spacing halves
        (ONE, (p25 + 1) | SIGN),
        (ONE, (p25 - 1) | SIGN),
        (ONE, 1),
        (ONE, 1 | SIGN),
        (0x4B800000, ONE),  # 2**24 + 1
        (0x4B800001, ONE),  # 2**24 + 3
        (0x4B800000, ONE | SIGN),  # 2**24 - 1, exact
        (0x4C000000, ONE | SIGN),  # 2**25 - 1
        (FLT_MIN, 1 | SIGN),  # the largest subnormal, exact
        (0x007FFFFF, 1),  # FLT_MIN, exact
        (0x007FFFFF, 0x007FFFFF),
        (1, 1),
        (1, 1 | SIGN),
        (ONE, 0x3F7FFFFF | SIGN),  # 2**-24, exact
        (FLT_MIN, 0x00800001 | SIGN),
    ]
    extra += [(a ^ SIGN, b ^ SIGN) for a, b in extra]
    return [*itertools.product(CORE, CORE), *extra]


ADD_RANDOM = (
    (4, add_near),
    (3, add_tie),
    (2, add_cancel),
    (2, add_overflow),
    (1, add_small),
    (2, add_far),
    (2, with_special),
    (1, two_specials),
    (2, two_sparse),
    (1, two_random),
)

# --- a * b ---


def mul_tie(s: Source) -> tuple[int, int]:
    """Odd factors of 25 to 27 bits together: a product of 24 bits (exact)
    to 27 bits, mostly 25, which is a tie."""
    total = s.choice((25, 25, 26, 27))
    width = s.below(total - 24, 25)
    x, y = s.exponents(s.below(-100, 101))
    return s.placed(s.odd(width), x), s.placed(s.odd(total - width), y)


def small_mantissa(s: Source) -> tuple[int, int]:
    """(m, e): m * 2**e has 1 to 24 bits below the subnormal spacing."""
    lost = s.below(1, 25)
    mantissa = s.bits(24 - lost) << lost | s.lost_bits(lost)
    return mantissa or 1, -149 - lost


def mul_small(s: Source) -> tuple[int, int]:
    """A subnormal product that loses 1 to 24 bits, by a power of two."""
    mantissa, exponent = small_mantissa(s)
    x, y = s.exponents(mantissa.bit_length() - 1 + exponent)
    return s.swap(s.placed(mantissa, x), s.placed(1, y))


def mul_range(s: Source) -> tuple[int, int]:
    """A product placed anywhere, often at an end of the exponent range."""
    x, y = s.exponents(s.result_exponent())
    return s.placed(s.odd(24), x), s.placed(s.odd(24), y)


def mul_threshold(s: Source) -> tuple[int, int]:
    """b is the float nearest to target / a."""
    target = s.near_threshold()
    x, _ = s.exponents(ilog2(target.numerator, target.denominator))
    a = s.placed(s.odd(24), x)
    return s.swap(a, neighbour(nearest(target / abs(value(a))), s.below(-1, 2)) ^ s.sign())


def mul_directed() -> list[tuple[int, int]]:
    extra = [
        (make(4097, 0), make(4097, 0)),  # 2**24 + 2**13 + 1: a tie, even below
        (make(4097, 0), make(4099, 0)),  # a tie, even above
        (make(4095, 52), make(4097, 52)),  # (2**24 - 1) * 2**104 = FLT_MAX, exact
        (make(18631, 51), make(1801, 52)),  # (2**25 - 1) * 2**103: the tie with 2**128
        (make(1, 64), make(1, 64)),  # 2**128
        (FLT_MAX, ONE + 1),
        (FLT_MAX, 0x3F7FFFFF),
        (make(1, -63), make(1, -63)),  # FLT_MIN, exact
        (make(4095, -75), make(4097, -75)),  # 2**-126 - 2**-150: tiny, rounds to FLT_MIN
        (make(18631, -75), make(1801, -76)),  # 2**-126 - 2**-151: not tiny in rne, rmm, rup
        (make(8191, -76), make(8193, -76)),  # 2**-126 - 2**-152
        (make(262657, -78), make(511, -75)),  # 2**-126 - 2**-153
        (make(1, -75), make(1, -75)),  # 2**-150: a tie between 0 and the smallest subnormal
        (make(3, -75), make(1, -75)),  # 3 * 2**-150: a tie between 1 and 2 subnormal steps
        (make(5, -75), make(1, -75)),
        (make(1, -75), make(1, -76)),  # 2**-151
        (make(1, -75) + 1, make(1, -75)),  # just above 2**-150
        (make(1, -75) - 1, make(1, -74)),  # just below 2**-150
        (FLT_MIN, 0x3F7FFFFF),  # FLT_MIN * (1 - 2**-24)
        (0x00FFFFFF, make(1, -1)),  # (2**24 - 1) * 2**-150
        (0x007FFFFF, 0x3F000000),
        (1, 0x3F000000),  # half the smallest subnormal
        (1, 0x3F000001),
        (1, 0x3EFFFFFF),
        (1, 0x3FC00000),  # 1.5 subnormal steps
        (3, 0x3F000000),
    ]
    extra += [(a ^ SIGN, b) for a, b in extra] + [(a ^ SIGN, b ^ SIGN) for a, b in extra]
    return [*itertools.product(CORE, CORE), *extra]


MUL_RANDOM = (
    (3, two_finite),
    (3, mul_tie),
    (3, mul_small),
    (3, mul_range),
    (3, mul_threshold),
    (2, with_special),
    (1, two_specials),
    (1, two_sparse),
    (1, two_random),
)

# --- a / b ---


def div_exact(s: Source) -> tuple[int, int]:
    """b divides a: an exact quotient of at most 12 bits."""
    divisor = s.odd(s.below(1, 13))
    dividend = divisor * s.odd(s.below(1, 13))
    return s.placed(dividend, s.below(-60, 61)), s.placed(divisor, s.below(-60, 61))


def div_close(s: Source, width: int) -> tuple[int, int]:
    """Mantissas with a * 2**width = b * q + r for a q of `width` bits and a
    tiny r: the quotient is q plus r/b. With 25 bits q is odd, a tie of
    the quotient, missed by less than 2**-20 of a half ulp; with 24 bits q
    is a float, missed by as little."""
    modulus = 1 << width
    while True:
        b = s.odd(24)
        r = s.choice((1, -1)) * (2 * s.below(8) + 1)
        q = -r * pow(b, -1, modulus) % modulus
        a, rest = divmod(b * q + r, modulus)
        if q >> (width - 1) and a >> 23 == 1:
            assert rest == 0
            x, y = s.exponents(s.below(-100, 101), difference=True)
            return s.placed(a, x), s.placed(b, y)


def div_near_tie(s: Source) -> tuple[int, int]:
    return div_close(s, 25)


def div_near_exact(s: Source) -> tuple[int, int]:
    return div_close(s, 24)


def div_small(s: Source) -> tuple[int, int]:
    """A subnormal quotient that loses 1 to 24 bits, by a power of two."""
    mantissa, exponent = small_mantissa(s)
    x, y = s.exponents(mantissa.bit_length() - 1 + exponent, difference=True)
    return s.placed(mantissa, x), s.placed(1, y)


def div_range(s: Source) -> tuple[int, int]:
    x, y = s.exponents(s.result_exponent(), difference=True)
    return s.placed(s.odd(24), x), s.placed(s.odd(24), y)


def div_threshold(s: Source) -> tuple[int, int]:
    """a is the float nearest to target * b."""
    target = s.near_threshold()
    _, y = s.exponents(ilog2(target.numerator, target.denominator), difference=True)
    b = s.placed(s.odd(24), y)
    return neighbour(nearest(target * abs(value(b))), s.below(-1, 2)) ^ s.sign(), b


def div_directed() -> list[tuple[int, int]]:
    half = 0x3F000000
    extra = [
        (FLT_MAX, half),  # overflow
        (FLT_MAX, 0x3F7FFFFF),  # just above FLT_MAX: overflow depends on the mode
        (FLT_MAX, ONE + 1),
        (0x7F000000, half),  # exactly 2**128
        (ONE, FLT_MAX),
        (ONE, 1),  # 2**149: overflow
        (FLT_MIN, 0x40000000),  # 2**-127, exact
        (FLT_MIN, 0x40400000),
        (1, 0x40000000),  # 2**-150: the tie between 0 and the smallest subnormal
        (3, 0x40000000),  # 1.5 subnormal steps
        (5, 0x40000000),
        (1, 0x40800000),
        (1, 0x3FFFFFFF),  # just above half the smallest subnormal
        (1, 0x40000001),  # just below
        (0x00FFFFFF, 0x40000000),  # (2**24 - 1) * 2**-150: tiny, rounds to FLT_MIN
        (0x00FFFFFF, 0x40800000),
        (FLT_MIN, ONE + 1),  # just below FLT_MIN
        (0x007FFFFF, 0x3F7FFFFF),
        (0x007FFFFF, 0x007FFFFF),
        (1, 1),
        (1, 0x007FFFFF),
        (ONE, 0x41200000),  # 1 / 10
        (0x40000000, 0x40400000),  # 2 / 3
        (ONE, 0x3F7FFFFF),  # 1 / (1 - 2**-24)
        (0x3F7FFFFF, ONE + 1),
    ]
    extra += [(a ^ SIGN, b) for a, b in extra] + [(a, b ^ SIGN) for a, b in extra]
    return [*itertools.product(CORE, CORE), *extra]


DIV_RANDOM = (
    (3, two_finite),
    (3, div_near_tie),
    (2, div_near_exact),
    (2, div_exact),
    (3, div_small),
    (2, div_range),
    (2, div_threshold),
    (2, with_special),
    (1, two_specials),
    (1, two_sparse),
    (1, two_random),
)

# --- sqrt(a) ---


def sqrt_any(s: Source) -> tuple[int]:
    return (s.finite() & MAGNITUDE,)


def sqrt_subnormal(s: Source) -> tuple[int]:
    return (s.below(1, FLT_MIN),)


def sqrt_square(s: Source) -> tuple[int]:
    """A perfect square, or a float next to one."""
    root = s.odd(s.below(1, 13))
    return (make(root * root, 2 * s.below(-60, 51)) + s.choice((0, 0, -1, 1)),)


def sqrt_power(s: Source) -> tuple[int]:
    """A power of two or a float next to one."""
    return ((s.below(1, 255) << 23) + s.choice((-2, -1, 0, 1, 2)),)


def root_modulo(r: int, width: int) -> int:
    """An odd y with y * y == r modulo 2**width, for an r == 1 modulo 8."""
    y = 1
    for k in range(3, width):  # here y * y == r modulo 2**k
        if (y * y - r) >> k & 1:
            y += 1 << (k - 1)
    return y


def sqrt_close(s: Source, width: int) -> tuple[int]:
    """An operand y*y - r for an odd y of `width` bits and a tiny r, scaled
    by a power of four: its root is y minus about r/2y. With 25 bits y is a
    tie of the result, missed by about 2**-20 of a half ulp or less; with 24
    bits y is a float, missed by as little."""
    while True:
        r = 8 * s.below(-48, 49) + 1
        y = (s.choice((1, -1)) * root_modulo(r, width) + (s.bits(1) << (width - 1))) % (1 << width)
        square = y * y - r
        low = (square & -square).bit_length() - 1  # trailing zeros
        if y >> (width - 1) and (square >> low).bit_length() <= 24:
            return (make(square >> low, low + 2 * s.below(-85, 40)),)


def sqrt_near_tie(s: Source) -> tuple[int]:
    return sqrt_close(s, 25)


def sqrt_near_exact(s: Source) -> tuple[int]:
    return sqrt_close(s, 24)


def one_sparse(s: Source) -> tuple[int]:
    return (s.sparse() & MAGNITUDE,)


def one_random(s: Source) -> tuple[int]:
    return (s.bits(32),)


def one_directed() -> list[tuple[int]]:
    return [(x,) for x in SPECIALS]


def sqrt_directed() -> list[tuple[int]]:
    extra = [
        0x40800000,  # 4
        0x41100000,  # 9
        0x3E800000,  # 0.25
        0x40000001,
        0x3FFFFFFE,
        0x407FFFFF,  # just below 4
        0x40800001,
        0x00000004,
        0x00000009,
        0x00FFFFFE,
        0x4B800002,
        0x7EFFFFFF,
        0x7E800000,  # 2**126
    ]
    return [*one_directed(), *((x,) for x in extra)]


SQRT_RANDOM = (
    (4, sqrt_any),
    (1, sqrt_subnormal),
    (3, sqrt_near_tie),
    (2, sqrt_near_exact),
    (2, sqrt_square),
    (2, sqrt_power),
    (1, one_sparse),
    (1, one_random),
)

# --- a * b + c (the other fused instructions get -a and/or -c) ---


def fused_near(s: Source) -> tuple[int, int, int]:
    """The addend up to 28 binades above or below the product."""
    a, b = two_finite(s)
    exponent = (a >> 23 & 0xFF) + (b >> 23 & 0xFF) - 127 + s.below(-28, 29)
    return a, b, s.sign() | min(254, max(0, exponent)) << 23 | s.fraction()


def fused_cancel(s: Source) -> tuple[int, int, int]:
    """c is minus the rounded product, or next to that: the result is the
    rounding error of the product, which the fused instruction must not make."""
    a, b = two_finite(s)
    c = nearest(-value(a) * value(b))
    return a, b, neighbour(c, s.choice((0, 0, 0, 1, -1, 2, -2)))


def fused_tie(s: Source) -> tuple[int, int, int]:
    """A product of exactly 25 bits (a tie) or 24 (a float), and an addend
    far too small to be seen except through the direction of the rounding:
    27 to 140 binades below (more than a double holds), or zero."""
    width = s.below(1, 25)
    total = s.below(-90, 101)
    x, y = s.exponents(total)
    a, b = s.placed(s.odd(width), x), s.placed(s.odd(25 - width), y)
    if s.below(8) == 0:
        return a, b, s.sign()
    exponent = max(0, total + 127 - s.below(27, 141))
    return a, b, s.sign() | exponent << 23 | s.fraction()


def fused_half_ulp(s: Source) -> tuple[int, int, int]:
    """The product is half an ulp of c (a tie), next to that (below a
    double's precision of c), or between half an ulp and one."""
    c = s.finite(30, 254)
    half_ulp = (c >> 23 & 0xFF) - 127 - 24
    mantissa, exponent = s.choice(
        (
            (1 << 23, half_ulp),
            (1 << 23, half_ulp),
            ((1 << 23) + 1, half_ulp),
            ((1 << 24) - 1, half_ulp - 1),
            (3 << 22, half_ulp),
            (s.odd(24), half_ulp),
        )
    )
    x, y = s.exponents(exponent)
    return (*s.swap(s.placed(mantissa, x), s.placed(1, y)), c)


def fused_small(s: Source) -> tuple[int, int, int]:
    """c is a subnormal number or next to FLT_MIN and the product a few
    sixteenths of the subnormal spacing: results on both sides of FLT_MIN
    and of every tie there."""
    c = s.sign() | s.choice(
        (0, 1, 2, s.below(64), 0x7FFFFE, 0x7FFFFF, FLT_MIN, FLT_MIN + 1, s.bits(23), s.bits(24))
    )
    lost = s.below(1, 5)
    mantissa = s.odd(s.below(1, lost + 4))
    x, y = s.exponents(mantissa.bit_length() - 1 - 149 - lost)
    return (*s.swap(s.placed(mantissa, x), s.placed(1, y)), c)


def fused_overflow(s: Source) -> tuple[int, int, int]:
    """c next to FLT_MAX and a product of about half an ulp of it, or a
    product around 2**128 and a large c."""
    if s.bits(1):
        sign = s.sign()
        c = sign | FLT_MAX - s.choice((0, 0, 0, 1, 2))
        mantissa = s.choice((1 << 23, 1 << 23, (1 << 23) + 1, (1 << 24) - 1, s.odd(24)))
        x, y = s.exponents(s.choice((103, 103, 103, 102, 104)))
        a = make(mantissa, x - 23) | (sign if s.below(8) else sign ^ SIGN)
        return (*s.swap(a, make(1, y)), c)
    x, y = s.exponents(s.below(125, 129))
    return s.placed(s.odd(24), x), s.placed(s.odd(24), y), s.finite(225, 254)


def fused_zero(s: Source) -> tuple[int, int, int]:
    """A zero product, an exactly cancelled one, or a zero addend."""
    kind = s.below(3)
    if kind == 0:
        other = s.choice((s.finite(), s.special()))
        return (*s.swap(s.sign(), other), s.choice((s.finite(0, 254), s.sign())))
    if kind == 1:
        a = s.placed(s.odd(s.below(1, 13)), s.below(-40, 41))
        b = s.placed(s.odd(s.below(1, 13)), s.below(-40, 41))
        return a, b, nearest(-value(a) * value(b))
    return s.finite(), s.finite(), s.sign()


def fused_threshold(s: Source) -> tuple[int, int, int]:
    """A product next to an overflow or underflow threshold (as for fmul)
    and an addend that is zero or far below it."""
    a, b = mul_threshold(s)
    return a, b, s.sign() | s.choice((0, 0, 1, s.below(1, 1 << 20)))


def fused_special(s: Source) -> tuple[int, int, int]:
    """One to three special operands."""
    count = s.below(1, 4)
    operands = [s.special() if i < count else s.finite() for i in range(3)]
    for i in (2, 1):  # shuffle
        j = s.below(i + 1)
        operands[i], operands[j] = operands[j], operands[i]
    return operands[0], operands[1], operands[2]


def fused_sparse(s: Source) -> tuple[int, int, int]:
    return s.sparse(), s.sparse(), s.sparse()


def fused_random(s: Source) -> tuple[int, int, int]:
    return s.bits(32), s.bits(32), s.bits(32)


def fused_directed() -> list[tuple[int, int, int]]:
    tiny, small = 1, make(1, -60)
    extra = [
        (make(4097, -12), make(4097, -12), small),  # a tie plus or minus almost nothing
        (make(4097, -12), make(4097, -12), small | SIGN),
        (make(4097, 0), make(4097, 0), tiny),
        (make(4097, 0), make(4097, 0), tiny | SIGN),
        (make(4097, 0), make(4099, 0), tiny),
        (make(4097, 0), make(4099, 0), tiny | SIGN),
        (make(4095, 0), make(4097, 0), tiny),  # 2**24 - 1 exactly, plus almost nothing
        (make(4095, 0), make(4097, 0), tiny | SIGN),
        (ONE, ONE, make(1, -24)),  # the addend is half an ulp of the product
        (ONE + 1, ONE, make(1, -24)),
        (ONE, make(1, -24), ONE),  # the product is half an ulp of the addend
        (ONE + 1, make(1, -24), ONE),  # ... and a little more
        (0x3F7FFFFF, make(1, -24), ONE),  # ... and a little less
        (ONE + 1, make(1, -24), ONE + 1),
        (FLT_MAX, ONE, HALF_ULP_OF_MAX),  # the tie between FLT_MAX and 2**128
        (FLT_MAX, ONE, HALF_ULP_OF_MAX - 1),
        (ONE, HALF_ULP_OF_MAX, FLT_MAX),
        (ONE + 1, HALF_ULP_OF_MAX, FLT_MAX),
        (0x3F7FFFFF, HALF_ULP_OF_MAX, FLT_MAX),
        (FLT_MAX, 0x40000000, FLT_MAX | SIGN),  # 2*FLT_MAX - FLT_MAX: no overflow in between
        (FLT_MAX, FLT_MAX, INF | SIGN),
        (make(1, 64), make(1, 64), FLT_MAX | SIGN),  # 2**128 - FLT_MAX = 2**104, exact
        (make(1, 64), make(1, 64), 0x7F000000 | SIGN),
        (make(1, 64), make(1, 63), FLT_MAX),
        (make(1, -75), make(1, -76) | SIGN, FLT_MIN),  # 2**-126 - 2**-151: not tiny in rne
        (make(1, -75), make(1, -75) | SIGN, FLT_MIN),  # 2**-126 - 2**-150: tiny, a tie
        (make(1, -75), make(1, -77) | SIGN, FLT_MIN),
        (make(1, -75), make(3, -77) | SIGN, FLT_MIN),
        (make(1, -75), make(1, -75), FLT_MIN),  # 2**-126 + 2**-150: a tie above FLT_MIN
        (make(1, -75), make(1, -75), 0),  # 2**-150
        (make(1, -75), make(1, -75), 1),  # 1.5 subnormal steps
        (make(1, -75), make(1, -75), 1 | SIGN),  # -0.5 subnormal steps
        (make(1, -75), make(1, -76), 0x007FFFFF),
        (make(1, -75), make(1, -75), 0x007FFFFF),  # FLT_MIN - 2**-150
        (make(1, -75), make(1, -90), 0),
        (ONE, ONE, ONE | SIGN),  # exact zeros
        (ONE | SIGN, ONE, ONE),
        (ONE | SIGN, ONE | SIGN, ONE | SIGN),
        (0x40400000, 0x3EAAAAAB, ONE | SIGN),  # 3 * float(1/3) - 1: exact, tiny
        (0x3F7FFFFF, 0x3F7FFFFF, ONE | SIGN),
        (ONE + 1, ONE + 1, ONE | SIGN),  # (1 + ulp)**2 - 1: needs all 48 bits
        (1, 1, 0),  # 2**-298
        (1, 1 | SIGN, 0),
        (1, 1, FLT_MAX),
        (1, 1 | SIGN, FLT_MAX),
    ]
    extra += [(a ^ SIGN, b, c ^ SIGN) for a, b, c in extra]
    return [*itertools.product(FUSED_CORE, repeat=3), *extra]


FUSED_RANDOM = (
    (4, fused_near),
    (2, fused_cancel),
    (4, fused_tie),
    (3, fused_half_ulp),
    (3, fused_small),
    (2, fused_overflow),
    (1, fused_zero),
    (2, fused_threshold),
    (3, fused_special),
    (1, fused_sparse),
    (1, fused_random),
)

# --- float to integer ---


def to_int_fraction(s: Source) -> tuple[int]:
    """Below 2**24 in magnitude, with fraction bits."""
    return (s.finite(117, 150),)


def to_int_half(s: Source) -> tuple[int]:
    """An integer plus one half, a tie; or the float next to it."""
    half = make(2 * s.bits(s.below(1, 23)) + 1, -1, s.bits(1))
    return (neighbour(half, s.choice((0, 0, 0, -1, 1))),)


def to_int_tiny(s: Source) -> tuple[int]:
    """Below 1 in magnitude."""
    return (s.finite(0, 126),)


def to_int_limit(s: Source) -> tuple[int]:
    """Next to 2**31 or 2**32, where the results stop fitting."""
    return (s.sign() | s.choice((0x4F000000, 0x4F800000)) + s.below(-3, 4),)


def to_int_integer(s: Source) -> tuple[int]:
    return (make(s.bits(s.below(1, 25)) | 1, 0, s.bits(1)),)


def to_int_large(s: Source) -> tuple[int]:
    """2**23 and beyond: an integer, often out of range."""
    return (s.finite(150, 254),)


def to_int_directed() -> list[tuple[int]]:
    extra = []
    for numerator, shift in (
        (1, 2),  # 0.25
        (1, 1),
        (3, 2),
        (3, 1),  # 1.5
        (5, 1),  # 2.5
        (7, 1),
        (5, 2),
        (7, 2),
        (9, 3),
        ((1 << 24) - 1, 1),  # 2**23 - 0.5
        ((1 << 24) - 1, 0),
        ((1 << 31) - 128, 0),
        ((1 << 31) + 256, 0),
        ((1 << 32) - 256, 0),
        ((1 << 32) + 512, 0),
        ((1 << 30) + 128, 0),
    ):
        x = make(numerator, -shift)
        extra += [x, x | SIGN]
    extra += [0x3EFFFFFF, 0xBEFFFFFF, 0x3F000001, 0xBF000001, 0x3F7FFFFF, 0xBF7FFFFF]
    return [*one_directed(), *((x,) for x in extra)]


TO_INT_RANDOM = (
    (4, to_int_fraction),
    (3, to_int_half),
    (2, to_int_tiny),
    (3, to_int_limit),
    (2, to_int_integer),
    (2, to_int_large),
    (1, one_random),
)

# --- integer to float ---


def int_any(s: Source) -> tuple[int]:
    """Any number of significant bits; negative (or large) half of the time."""
    x = s.bits(s.below(1, 33))
    return (-x & MASK32 if s.bits(1) else x,)


def int_tie(s: Source) -> tuple[int]:
    """25 to 32 significant bits, of which those that do not fit are
    exactly one half, or next to it."""
    lost = s.below(1, 9)
    x = s.odd(24) << lost | s.lost_bits(lost)
    return (-x & MASK32 if s.bits(1) else x,)


def int_power(s: Source) -> tuple[int]:
    return (((1 << s.below(33)) + s.below(-2, 3)) & MASK32,)


def int_directed() -> list[tuple[int]]:
    values = [0, 1, 2, 3, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFF, 0xFFFFFFFE]
    for x in (
        (1 << 24) - 1,
        1 << 24,
        (1 << 24) + 1,  # a tie, even below
        (1 << 24) + 2,
        (1 << 24) + 3,  # a tie, even above
        (1 << 25) + 2,
        (1 << 25) + 6,
        (1 << 25) + 1,
        (1 << 25) + 3,
        0x7FFFFF80,  # 2**31 - 128, a float
        0x7FFFFFBF,
        0x7FFFFFC0,  # the tie between it and 2**31
        0x7FFFFFC1,
        0xFFFFFF00,  # 2**32 - 256, a float (as an unsigned number)
        0xFFFFFF7F,
        0xFFFFFF80,  # the tie between it and 2**32
        0xFFFFFF81,
        0x80000080,  # the tie between 2**31 and 2**31 + 256
        0x80000180,
        0x80000081,
        0x8000007F,
    ):
        values += [x, -x & MASK32]
    return [(x,) for x in values]


INT_RANDOM = ((3, int_any), (3, int_tie), (1, int_power), (1, one_random))

# --- instructions that only look at the bits or compare ---


def pair_equal(s: Source) -> tuple[int, int]:
    a = s.choice((s.finite(0, 254), s.special()))
    return a, a


def pair_adjacent(s: Source) -> tuple[int, int]:
    a = s.finite(0, 254)
    return s.swap(a, a & SIGN | max(0, min(INF, (a & MAGNITUDE) + s.choice((-1, 1)))))


def pair_opposite(s: Source) -> tuple[int, int]:
    a = s.choice((s.finite(0, 254), s.special()))
    return a, a ^ SIGN


def pair_close(s: Source) -> tuple[int, int]:
    """The same sign and exponent."""
    a = s.finite(0, 254)
    return a, a & 0xFF800000 | s.fraction()


def pair_directed() -> list[tuple[int, int]]:
    return [
        *itertools.product(CORE, CORE),
        *((x, x) for x in SPECIALS),
        *((x, x ^ SIGN) for x in SPECIALS),
        *itertools.product(NANS, NANS),
    ]


PAIR_RANDOM = (
    (2, two_random),
    (2, pair_equal),
    (2, pair_adjacent),
    (1, pair_opposite),
    (2, pair_close),
    (2, with_special),
    (1, two_specials),
)


def bits_class(s: Source) -> tuple[int]:
    """Every class of fclass equally often."""
    kind = s.below(5)
    if kind == 0:
        return (s.finite(),)
    if kind == 1:
        return (s.sign() | s.below(1, FLT_MIN),)  # subnormal
    if kind == 2:
        return (s.sign() | INF | s.below(1, QUIET),)  # signalling NaN
    if kind == 3:
        return (s.sign() | INF | QUIET | s.bits(22),)  # quiet NaN
    return (s.sign() | s.choice((0, INF)),)


BITS_RANDOM = ((1, one_random), (1, bits_class))

# family -> (the directed vectors, (weight, generator) of the random ones)
FAMILIES = {
    "add": (add_directed, ADD_RANDOM),
    "mul": (mul_directed, MUL_RANDOM),
    "div": (div_directed, DIV_RANDOM),
    "sqrt": (sqrt_directed, SQRT_RANDOM),
    "fused": (fused_directed, FUSED_RANDOM),
    "to_int": (to_int_directed, TO_INT_RANDOM),
    "int": (int_directed, INT_RANDOM),
    "pair": (pair_directed, PAIR_RANDOM),
    "bits": (one_directed, BITS_RANDOM),
}


@dataclass(frozen=True)
class Instr:
    name: str
    sources: str  # the register class of each source operand: f or x
    result: str  # the register class of rd
    rounded: bool  # takes a rounding mode
    model: Callable[..., tuple[int, int]]
    family: str  # which operands
    flip: tuple[int, ...] = ()  # sign changes that turn the family's operands into its own


INSTRUCTIONS = (
    Instr("fadd.s", "ff", "f", True, fadd, "add"),
    Instr("fsub.s", "ff", "f", True, fsub, "add", (0, SIGN)),
    Instr("fmul.s", "ff", "f", True, fmul, "mul"),
    Instr("fdiv.s", "ff", "f", True, fdiv, "div"),
    Instr("fsqrt.s", "f", "f", True, fsqrt, "sqrt"),
    Instr("fmadd.s", "fff", "f", True, fmadd, "fused"),
    Instr("fmsub.s", "fff", "f", True, fmsub, "fused", (0, 0, SIGN)),
    Instr("fnmsub.s", "fff", "f", True, fnmsub, "fused", (SIGN, 0, 0)),
    Instr("fnmadd.s", "fff", "f", True, fnmadd, "fused", (SIGN, 0, SIGN)),
    Instr("fcvt.w.s", "f", "x", True, fcvt_w_s, "to_int"),
    Instr("fcvt.wu.s", "f", "x", True, fcvt_wu_s, "to_int"),
    Instr("fcvt.s.w", "x", "f", True, fcvt_s_w, "int"),
    Instr("fcvt.s.wu", "x", "f", True, fcvt_s_wu, "int"),
    Instr("fmin.s", "ff", "f", False, fmin, "pair"),
    Instr("fmax.s", "ff", "f", False, fmax, "pair"),
    Instr("fsgnj.s", "ff", "f", False, fsgnj, "pair"),
    Instr("fsgnjn.s", "ff", "f", False, fsgnjn, "pair"),
    Instr("fsgnjx.s", "ff", "f", False, fsgnjx, "pair"),
    Instr("feq.s", "ff", "x", False, feq, "pair"),
    Instr("flt.s", "ff", "x", False, flt, "pair"),
    Instr("fle.s", "ff", "x", False, fle, "pair"),
    Instr("fclass.s", "f", "x", False, fclass, "bits"),
    Instr("fmv.x.w", "f", "x", False, move, "bits"),
    Instr("fmv.w.x", "x", "f", False, move, "bits"),
)


@dataclass
class Table:
    """The vectors of one instruction and what they must give."""

    instr: Instr
    operands: list[tuple[int, ...]]
    expected: list[tuple[tuple[int, int], ...]]  # per vector: (result, flags) of every mode
    directed: int  # how many of the vectors, the first ones, are directed

    @property
    def modes(self) -> int:
        return len(MODES) if self.instr.rounded else 1

    @property
    def record_words(self) -> int:
        """Operands, one result per mode, and the flags of all modes in one word."""
        return len(self.instr.sources) + self.modes + 1

    def every(self, stride: int) -> Table:
        return Table(self.instr, self.operands[::stride], self.expected[::stride], 0)


def build_table(instr: Instr, seed: int, count: int) -> Table:
    directed, random_kinds = FAMILIES[instr.family]
    source = Source(f"{seed}/{instr.name}")
    kinds = [kind for weight, kind in random_kinds for _ in range(weight)]
    vectors = directed()
    n_directed = len(vectors)
    while len(vectors) < count:
        vectors.append(source.choice(kinds)(source))
    if instr.flip:
        vectors = [tuple(x ^ f for x, f in zip(v, instr.flip, strict=True)) for v in vectors]
    modes = range(len(MODES)) if instr.rounded else (RNE,)
    expected = [tuple(instr.model(*v, rm) for rm in modes) for v in vectors]
    return Table(instr, vectors, expected, n_directed)


# ---------------------------------------------------------------------------
# The assembly programs
# ---------------------------------------------------------------------------
# A program is a sequence of loops followed by the tables they walk. One
# loop runs the vectors of one table under one rounding mode, in one of two
# ways (static: the mode is in the instruction; dynamic: it is in frm), and
# with the instructions around the tested one in one of two layouts.
#
# Registers: s0 vectors run, s1 mismatches, s2 the current record, s3 the
# end of the table, s4 the number of the loop, s5..s8 the first mismatch
# (loop, offset of the record, result, flags), s9 mismatches of the loop,
# s10 a scratch word, s11 the start of the table, t0 an integer operand,
# t1/t2 the expected result/flags, t3/t4 what the simulator gave.

MAX_LINES = 8192  # of a source file, a limit of the assembler
MAX_OPERAND_TEXT = 255  # characters of the operands of one line, another one
LINE_BUDGET = 7800
WORDS_PER_LINE = 16
LOOP_LINES = 34  # at most, in the source of one loop
FIXED_LINES = 64  # at most, in the rest of the code
RESULT_BUDGET = 150_000  # comparisons per program: about a second of the slowest model
REPORT_LIMIT = 50  # mismatches a loop prints; the others are only counted
PIPELINE_STRIDE = 4  # the pipeline runs every fourth vector

ROUTINES = f"""\
# A mismatch: s4 = loop, s2 = record, t3 = result, t4 = flags.
report:
    bne  s1, x0, report_count
    addi s5, s4, 0
    sub  s6, s2, s11
    addi s7, t3, 0
    addi s8, t4, 0
report_count:
    addi s1, s1, 1
    addi s9, s9, 1
    addi t5, x0, {REPORT_LIMIT}
    blt  t5, s9, report_done
    addi a1, s4, 0
    jal  t6, print32
    sub  a1, s2, s11
    jal  t6, print32
    addi a1, t3, 0
    jal  t6, print32
    addi a1, t4, 0
    jal  t6, print32
report_done:
    jalr x0, 0(ra)

# The end of a loop that had mismatches: s4 = loop, s9 = how many.
summary:
    lui  a1, 0x80000
    or   a1, a1, s4
    jal  t6, print32
    addi a1, s9, 0
    jal  t6, print32
    addi a1, x0, 0
    jal  t6, print32
    jal  t6, print32
    jalr x0, 0(ra)

# Prints a1 as two negative numbers, -(high half + 1) and -(low half + 1).
# The system call prints no separator: the minus signs are the separators.
print32:
    addi a7, x0, 1
    srli a0, a1, 16
    xori a0, a0, -1
    ecall
    slli a0, a1, 16
    srli a0, a0, 16
    xori a0, a0, -1
    ecall
    jalr x0, 0(t6)
"""
SUMMARY_TAG = 0x80000000  # in the first value of a printed record


@dataclass
class Loop:
    table: Table
    first: int  # the first vector of the table it runs
    count: int
    label: str  # of its data
    mode: int
    dynamic: bool
    layout: int

    @property
    def what(self) -> str:
        if not self.table.instr.rounded:
            return f"layout {self.layout + 1}"
        return f"{MODES[self.mode]}, {'dynamic' if self.dynamic else 'static'} rounding"


@dataclass
class Program:
    path: Path
    loops: list[Loop] = field(default_factory=list)
    results: int = 0  # comparisons it makes
    # (label of the data, vector, mode) -> the corrupted (result, flags) in its table
    injected: dict[tuple[str, int, int], tuple[int, int]] = field(default_factory=dict)


def plan_programs(tables: list[Table]) -> list[list[tuple[Table, int, int]]]:
    """Splits the tables into programs that respect the assembler's limits:
    lists of (table, first vector, number of vectors)."""
    programs: list[list[tuple[Table, int, int]]] = []
    parts: list[tuple[Table, int, int]] = []
    lines, results = FIXED_LINES, 0
    for table in tables:
        loops = 2 * table.modes
        first, total = 0, len(table.operands)
        while first < total:
            room = (LINE_BUDGET - lines - loops * LOOP_LINES - 4) * WORDS_PER_LINE
            fit = min(room // table.record_words, (RESULT_BUDGET - results) // loops)
            count = min(total - first, fit)
            if count < min(total - first, 256):  # not worth it: start another program
                programs.append(parts)
                parts, lines, results = [], FIXED_LINES, 0
                continue
            parts.append((table, first, count))
            lines += loops * LOOP_LINES + 4 + -(-count * table.record_words // WORDS_PER_LINE)
            results += loops * count
            first += count
    if parts:
        programs.append(parts)
    return programs


def loop_code(ident: int, loop: Loop, registers: random.Random) -> list[str]:
    """The source of one loop."""
    ins, mode = loop.table.instr, loop.mode
    n_sources = len(ins.sources)
    size = 4 * loop.table.record_words
    result_at = 4 * (n_sources + (mode if ins.rounded else 0))
    flags_at = size - 4
    tag = f"L{ident}"

    # Any FP registers: distinct sources, and a destination that may be one of them.
    sources = [
        f"f{r}" if c == "f" else "t0"
        for c, r in zip(ins.sources, registers.sample(range(32), 3), strict=False)
    ]
    dest = f"f{registers.randrange(32)}" if ins.result == "f" else "t3"
    operation = f"    {ins.name} {dest}, {', '.join(sources)}"
    if ins.rounded and not loop.dynamic:
        operation += f", {MODES[mode]}"

    # frm: the mode for a dynamic loop, and another one for a static loop,
    # which must not look at it.
    frm = mode if loop.dynamic else (mode + 1 + ident % 4) % 5
    expect = [f"    lw   t1, {result_at}(s2)", f"    lw   t2, {flags_at}(s2)"]
    if ins.rounded:
        if mode:
            expect.append(f"    srli t2, t2, {5 * mode}")
        expect.append("    andi t2, t2, 31")

    code = [
        f"# loop {ident}: {ins.name}, {loop.what},"
        f" vectors {loop.first}..{loop.first + loop.count - 1}",
        f"    li   s4, {ident}",
        f"    la   s11, {loop.label}",
        f"    la   s3, {loop.label}_end",
        "    addi s2, s11, 0",
        "    addi s9, x0, 0",
        f"    fsrmi {frm}",
        f"{tag}:",
    ]
    if loop.layout == 0:
        # Operands by flw well before the instruction; the flags are cleared
        # (and, for a dynamic loop, frm is written) right before it and read
        # right after it; the result is moved out last.
        for i, (kind, reg) in enumerate(zip(ins.sources, sources, strict=True)):
            code.append(f"    {'flw ' if kind == 'f' else 'lw  '} {reg}, {4 * i}(s2)")
        code += expect
        code.append("    fsflagsi 0")
        if ins.rounded and loop.dynamic:
            code.append(f"    fsrmi {frm}")
        code.append(operation)
        code.append("    frflags t4")
        if ins.result == "f":
            code.append(f"    fmv.x.w t3, {dest}")
        code.append(f"    bne  t3, t1, {tag}_bad")
    else:
        # Operands through integer registers and fmv.w.x, but the last one by
        # a load right before the instruction; frm was set before the loop;
        # the result goes through memory, or straight into the next
        # instruction if it is an integer; the flags are read after that.
        code += expect
        code.append("    fsflagsi 0")
        for i, (kind, reg) in enumerate(zip(ins.sources, sources, strict=True)):
            if kind == "x":
                code.append(f"    lw   {reg}, {4 * i}(s2)")
            elif i < n_sources - 1:
                code += [f"    lw   t5, {4 * i}(s2)", f"    fmv.w.x {reg}, t5"]
            else:
                code.append(f"    flw  {reg}, {4 * i}(s2)")
        code.append(operation)
        if ins.result == "f":
            code += [f"    fsw  {dest}, 0(s10)", "    lw   t3, 0(s10)"]
        else:
            code.append("    xor  t5, t3, t1")
        code.append("    frflags t4")
        if ins.result == "f":
            code.append(f"    bne  t3, t1, {tag}_bad")
        else:
            code.append(f"    bne  t5, x0, {tag}_bad")
    code += [
        f"    beq  t4, t2, {tag}_ok",
        f"{tag}_bad:",
        "    jal  ra, report",
        f"{tag}_ok:",
        "    addi s0, s0, 1",
        f"    addi s2, s2, {size}",
        f"    bne  s2, s3, {tag}",
        f"    beq  s9, x0, {tag}_end",
        "    jal  ra, summary",
        f"{tag}_end:",
    ]
    assert len(code) <= LOOP_LINES
    return code


def write_program(
    path: Path, parts: list[tuple[Table, int, int]], seed: int, inject: int
) -> Program:
    """Writes the program that runs these parts of tables."""
    program = Program(path)
    rng = random.Random(f"{seed}/{path.name}")
    code = ["main:", "    la   s10, scratch"]
    data = ["scratch:", "    .word 0"]
    records = []  # (label, table, vector) of every record, to choose what to corrupt
    for number, (table, first, count) in enumerate(parts):
        label = f"tab{number}"
        records += [(label, table, i) for i in range(first, first + count)]
        for mode in range(table.modes):
            for variant in range(2):
                # Static and dynamic rounding in one layout each, swapped
                # from one mode to the next. An instruction without a
                # rounding mode runs once in each layout.
                dynamic = table.instr.rounded and variant == 1
                loop = Loop(table, first, count, label, mode, dynamic, (mode + variant) % 2)
                code += loop_code(len(program.loops), loop, rng)
                program.loops.append(loop)
                program.results += count

    for label, table, i in rng.sample(records, min(inject, len(records))):
        mode = rng.randrange(table.modes)
        result, flags = table.expected[i][mode]
        if rng.getrandbits(1):
            result ^= 1 << rng.randrange(32)
        else:
            flags ^= 1 << rng.randrange(5)
        program.injected[label, i, mode] = (result, flags)

    for number, (table, first, count) in enumerate(parts):
        label = f"tab{number}"
        words = []
        for i in range(first, first + count):
            expected = [
                program.injected.get((label, i, m), e) for m, e in enumerate(table.expected[i])
            ]
            words += table.operands[i]
            words += [result for result, _ in expected]
            words.append(sum(flags << 5 * m for m, (_, flags) in enumerate(expected)))
        data.append(f"{label}:")
        for at in range(0, len(words), WORDS_PER_LINE):
            data.append(
                "    .word " + ",".join(f"0x{w:08x}" for w in words[at : at + WORDS_PER_LINE])
            )
        data.append(f"{label}_end:")

    code += ["    li   a7, 10", "    ecall", ""]
    lines = [*code, *ROUTINES.splitlines(), "", *data]
    assert len(lines) <= MAX_LINES, f"{len(lines)} lines"
    assert all(len(line) <= MAX_OPERAND_TEXT for line in lines)
    path.write_text("\n".join(lines) + "\n")
    return program


# ---------------------------------------------------------------------------
# Running the programs and reading what they report
# ---------------------------------------------------------------------------

CONFIGS = (  # name, simulator options, which vectors
    ("single-cycle", ["--single-cycle"], 1),
    ("pipeline, forwarding", ["--hazard", "forward"], PIPELINE_STRIDE),
    ("pipeline, stalling", ["--hazard", "stall"], PIPELINE_STRIDE),
)


@dataclass(frozen=True)
class Mismatch:
    instr: Instr
    mode: int
    operands: tuple[int, ...]
    expected: tuple[int, int]  # (result, flags) of the exact model
    got: tuple[int, int]  # ... of the simulator
    where: str  # configuration and kind of loop


@dataclass
class Outcome:
    """What one run of one program showed."""

    results: int = 0
    wrong: int = 0  # results that differ, or that could not be checked
    mismatches: list[Mismatch] = field(default_factory=list)  # those of them that are itemised
    problems: list[str] = field(default_factory=list)  # anything else that went wrong
    injected: int = 0  # corrupted expectations
    detected: int = 0  # ... that the program reported, with the right value
    per_instr: dict[str, list[int]] = field(default_factory=dict)  # name -> [results, wrong]


def parse_report(output: str) -> list[tuple[int, ...]] | None:
    """The records a program printed, four 32-bit values each; None if the
    output is not what the report routines print."""
    text = output.strip()
    if not text:
        return []
    if not text.startswith("-"):
        return None
    try:
        halves = [int(token) - 1 for token in text[1:].split("-")]
    except ValueError:
        return None
    if len(halves) % 8 or not all(0 <= half <= 0xFFFF for half in halves):
        return None
    values = [halves[i] << 16 | halves[i + 1] for i in range(0, len(halves), 2)]
    return [tuple(values[i : i + 4]) for i in range(0, len(values), 4)]


def run_program(program: Program, config: str, options: list[str]) -> Outcome:
    out = Outcome(results=program.results)
    for loop in program.loops:
        counts = out.per_instr.setdefault(loop.table.instr.name, [0, 0])
        counts[0] += loop.count
    # the injected errors every loop must report: (loop, vector) -> the true (result, flags)
    planted = {}
    for ident, loop in enumerate(program.loops):
        for (label, i, mode), _ in program.injected.items():
            if label == loop.label and mode == loop.mode:
                planted[ident, i] = loop.table.expected[i][mode]
    out.injected = len(planted)

    def unusable(problem: str) -> Outcome:
        """Nothing of this run can be trusted: every result counts as wrong."""
        out.problems.append(f"[{config}] {program.path.name}: {problem}")
        out.wrong = out.results
        for counts in out.per_instr.values():
            counts[1] = counts[0]
        out.mismatches.clear()
        out.detected = 0
        return out

    limit = 400 * program.results + 100_000  # generous: a vector takes about 20 cycles
    run = simlib.run(program.path, [*options, "--max-cycles", str(limit)])
    if run.problem:
        return unusable(run.problem)
    dump = run.dump
    if dump.status != "ECALL_EXIT":
        return unusable(f"status {dump.status}" + (f" ({dump.detail})" if dump.detail else ""))
    ran, differ = dump.regs[8], dump.regs[9]  # s0, s1
    if ran != program.results:
        return unusable(f"ran {ran} of {program.results} vectors")
    records = parse_report(dump.output)
    if records is None:
        return unusable(f"printed something that is not a report: {dump.output[:60]!r}")

    listed = dict.fromkeys(range(len(program.loops)), 0)
    counted = dict(listed)
    for first, second, third, fourth in records:
        ident = first & ~SUMMARY_TAG
        if ident >= len(program.loops):
            return unusable(f"reported a loop {ident} that does not exist")
        loop = program.loops[ident]
        if first & SUMMARY_TAG:
            counted[ident] = second
            continue
        index, rest = divmod(second, 4 * loop.table.record_words)
        if rest or index >= loop.count:
            return unusable(f"reported a record at offset {second} that does not exist")
        index += loop.first
        listed[ident] += 1
        got = (third, fourth)
        expected = loop.table.expected[index][loop.mode]
        if got != expected:
            where = f"{config}; {loop.what}"
            operands = loop.table.operands[index]
            out.mismatches.append(
                Mismatch(loop.table.instr, loop.mode, operands, expected, got, where)
            )
        elif planted.pop((ident, index), None) is not None:
            out.detected += 1
        else:
            return unusable(
                f"loop {ident} reported vector {index},"
                " whose result and flags are the expected ones"
            )
    if sum(counted.values()) != differ or any(
        listed[ident] != min(counted[ident], REPORT_LIMIT) for ident in listed
    ):
        return unusable(f"the printed report does not add up to the {differ} mismatches counted")
    if differ and records[0][:4] != (dump.regs[21], dump.regs[22], dump.regs[23], dump.regs[24]):
        return unusable("the first mismatch in s5..s8 is not the first one printed")

    for ident, loop in enumerate(program.loops):
        # Mismatches beyond the ones a loop prints are wrong results too;
        # so is a corrupted expectation that went unreported.
        missed = sum(1 for at in planted if at[0] == ident)
        true = sum(
            1
            for m in out.mismatches
            if m.where == f"{config}; {loop.what}" and m.instr is loop.table.instr
        )
        del true
        wrong = counted[ident] - listed[ident] + missed
        out.per_instr[loop.table.instr.name][1] += wrong
        out.wrong += wrong
    for mismatch in out.mismatches:
        out.per_instr[mismatch.instr.name][1] += 1
        out.wrong += 1
    for (ident, index), _ in sorted(planted.items()):
        loop = program.loops[ident]
        out.problems.append(
            f"[{config}] {program.path.name}: the corrupted expectation of vector {index} of"
            f" {loop.table.instr.name} ({loop.what}) was not reported"
        )
    return out


# ---------------------------------------------------------------------------
# The report
# ---------------------------------------------------------------------------


def flag_names(flags: int) -> str:
    names = [name for bit, name in FLAG_NAMES if flags & bit]
    if flags & ~0x1F:
        names.append("and bits that are not flags")
    return " ".join(names) or "none"


def describe(x: int) -> str:
    """The value of a float in C's hexadecimal notation."""
    sign = "-" if x & SIGN else "+"
    exponent, fraction = x >> 23 & 0xFF, x & 0x7FFFFF
    if exponent == 0xFF:
        if fraction == 0:
            return sign + "inf"
        return f"{sign}{'quiet' if fraction & QUIET else 'signalling'} NaN"
    if exponent == 0:
        if fraction == 0:
            return sign + "0"
        return f"{sign}0x0.{fraction << 1:06x}p-126"
    digits = f"{fraction << 1:06x}".rstrip("0")
    return f"{sign}0x1{'.' if digits else ''}{digits}p{exponent - 127:+d}"


def show(kind: str, x: int) -> str:
    """A register value: a float with its meaning, an integer in hex."""
    return f"0x{x:08x} ({describe(x)})" if kind == "f" else f"0x{x:08x}"


def print_mismatches(mismatches: list[Mismatch], limit: int | None) -> None:
    """Lists the mismatches; the same wrong answer in several loops or
    configurations is listed once."""
    groups: dict[tuple, list[str]] = {}
    for m in mismatches:
        groups.setdefault((m.instr.name, m.mode, m.operands, m.expected, m.got), []).append(m.where)
    by_instr = {m.instr.name: m.instr for m in mismatches}
    shown: dict[str, int] = {}
    for (name, mode, operands, expected, got), where in groups.items():
        ins = by_instr[name]
        shown[name] = shown.get(name, 0) + 1
        if limit is not None and shown[name] > limit:
            continue
        rounding = f", {MODES[mode]}" if ins.rounded else ""
        sources = "  ".join(
            f"rs{i + 1} = {show(kind, x)}"
            for i, (kind, x) in enumerate(zip(ins.sources, operands, strict=True))
        )
        print(f"MISMATCH {name}{rounding}:  {sources}")
        for title, (result, flags) in (("expected", expected), ("simulator", got)):
            shown_result = show(ins.result, result)
            print(f"    {title:<10}{shown_result}  flags 0x{flags:02x} ({flag_names(flags)})")
        print(f"    in: {' | '.join(dict.fromkeys(where))}")
    for name, count in shown.items():
        if limit is not None and count > limit:
            print(f"... and {count - limit} more wrong answers of {name} (-v lists them all)")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-v", "--verbose", action="store_true", help="every instruction and mismatch")
    ap.add_argument("--seed", type=int, default=1, help="of the random operands (default 1)")
    ap.add_argument(
        "--count",
        type=int,
        default=5000,
        metavar="N",
        help="vectors per instruction and rounding mode: the directed ones, which always"
        " run, and random ones to make N in all (default 5000)",
    )
    ap.add_argument("--keep", metavar="DIR", help="write the programs to DIR and leave them there")
    ap.add_argument(
        "--inject",
        type=int,
        default=0,
        metavar="N",
        help="self-test: corrupt N expected values per program; all must be reported",
    )
    a = ap.parse_args()

    if not simlib.RVSIM.exists():
        print("error: ./rvsim not found: run make first")
        return 2
    started = time.monotonic()
    tables = [build_table(instr, a.seed, a.count) for instr in INSTRUCTIONS]
    sampled = [table.every(PIPELINE_STRIDE) for table in tables]

    with tempfile.TemporaryDirectory(prefix="check_fp_") as temporary:
        directory = Path(a.keep) if a.keep else Path(temporary)
        directory.mkdir(parents=True, exist_ok=True)
        sets = {}
        for stride, name, chosen in ((1, "all", tables), (PIPELINE_STRIDE, "sample", sampled)):
            sets[stride] = [
                write_program(directory / f"fp_{name}_{n:02d}.s", parts, a.seed, a.inject)
                for n, parts in enumerate(plan_programs(chosen))
            ]
        jobs = [
            (program, config, options)
            for config, options, stride in CONFIGS
            for program in sets[stride]
        ]
        with ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
            outcomes = list(pool.map(lambda job: run_program(*job), jobs))

    total = wrong = injected = detected = 0
    mismatches: list[Mismatch] = []
    problems: list[str] = []
    per_config: dict[str, list[int]] = {}
    per_instr: dict[str, list[int]] = {}
    for (_, config, _), outcome in zip(jobs, outcomes, strict=True):
        total += outcome.results
        wrong += outcome.wrong
        injected += outcome.injected
        detected += outcome.detected
        mismatches += outcome.mismatches
        problems += outcome.problems
        counts = per_config.setdefault(config, [0, 0])
        counts[0] += outcome.results
        counts[1] += outcome.wrong
        for name, (results, bad) in outcome.per_instr.items():
            counts = per_instr.setdefault(name, [0, 0])
            counts[0] += results
            counts[1] += bad

    print_mismatches(mismatches, None if a.verbose else 5)
    for problem in problems:
        print(f"PROBLEM {problem}")
    if a.verbose:
        print(f"{'instruction':<11} {'vectors':>8} {'directed':>9} {'results':>9} {'wrong':>7}")
        for table in tables:
            results, bad = per_instr[table.instr.name]
            print(
                f"{table.instr.name:<11} {len(table.operands):>8} {table.directed:>9}"
                f" {results:>9} {bad:>7}"
            )
    for config, (results, bad) in per_config.items():
        print(f"{config:<22}{results:>9} results, {bad} wrong")
    if a.inject:
        print(f"self-test: {detected}/{injected} corrupted expectations were reported")
    print(
        f"{total - wrong}/{total} floating-point results match exact arithmetic"
        f" ({len(INSTRUCTIONS)} instructions, seed {a.seed}, {time.monotonic() - started:.1f} s)"
    )
    return 1 if wrong or problems else 0


if __name__ == "__main__":
    sys.exit(main())
