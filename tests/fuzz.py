#!/usr/bin/env python3
"""Differential fuzzer: random RV32IMF programs, RARS vs every rvsim configuration.

Each program is generated from (seed, index). RARS runs it as the reference, and ./rvsim runs it
under the single-cycle model and every pipeline configuration (hazard unit x branch predictor).
The final architectural state is then compared:

* RARS vs each configuration: the integer registers except zero/ra/sp/gp/tp and the buffer
  pointer s11 (their values depend on the memory layout), all FP registers, fcsr and the
  program's output.
* Each configuration vs the single-cycle model: every register, fcsr, pc, status, the output and
  the number of instructions retired.

Usage:
    python3 tests/fuzz.py                                 # 50 programs, random seed
    python3 tests/fuzz.py --count 500 --jobs 8 --seed 1
    python3 tests/fuzz.py --seed 1 --start 17 --count 1   # rerun one case
    python3 tests/fuzz.py --seed 1 --start 17 --emit      # print that case's program
    python3 tests/fuzz.py --no-rars --configs quick       # rvsim configurations only

RARS 1.6 deviates from the RISC-V spec in a few places, so while RARS is the reference the
generator stays inside what RARS models correctly:

* float->int conversions (fcvt.w.s, fcvt.wu.s) round ties away from zero under rne, so they
  always get an explicit rtz/rdn/rup/rmm;
* fcvt.wu.s raises NX on top of NV for negative inputs that round below zero, so it converts
  |x| instead;
* arithmetic (fadd/fsub/fmul/fdiv/fsqrt and the fused ops) passes NaN payloads and signalling
  NaNs through instead of returning the canonical NaN, and raises no NV for a signalling input,
  so those instructions only read registers that cannot hold a non-canonical NaN;
* the fused ops (fmadd/fmsub/fnmadd/fnmsub) also return a negative NaN, miss NV for inf*0+qNaN,
  crash on an infinite addend, and get the sign of a zero result wrong when the addend is zero
  or cancels the product exactly, so their multiplicands are values known to be finite and their
  addend is a freshly loaded moderate, nonzero constant with a long mantissa;
* a result that rounding carries past FLT_MAX gets no OF flag, and underflow is detected before
  rounding instead of after, so the FP data stays below 2^127 and avoids the smallest normal
  number. A mismatch that differs only in the OF/UF flag bits is reported as a suspected RARS
  quirk rather than a failure (--strict counts it as one);
* RARS NaN-boxes its 64-bit FP registers: an FP register that was never written reads as NaN
  there but as +0.0 in rvsim, so every program writes all 32 FP registers first;
* flt.s and fle.s give the wrong answer when their first operand is infinite (flt(-inf, 6) is 0),
  so that operand is a value known to be finite;
* misaligned loads and stores fault in RARS, so every access is naturally aligned;
* RARS spells the csrw/csrs/csrc pseudos with the operands swapped (csrw t1, fcsr), so the
  generator uses csrrw/csrrs/csrrc with rd = zero instead.

With --no-rars those limits are lifted and the programs also use calls, the stack and misaligned
accesses.
"""

from __future__ import annotations

import argparse
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass, field
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DEFAULT_JAR = Path.home() / "opt" / "rars" / "rars1_6.jar"
RARS_MAX_STEPS = 2_000_000
RARS_TIMEOUT = 180
RVSIM_TIMEOUT = 60

ABI = (
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6",
)  # fmt: skip
FABI = (
    "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7",
    "fs0", "fs1", "fa0", "fa1", "fa2", "fa3", "fa4", "fa5",
    "fa6", "fa7", "fs2", "fs3", "fs4", "fs5", "fs6", "fs7",
    "fs8", "fs9", "fs10", "fs11", "ft8", "ft9", "ft10", "ft11",
)  # fmt: skip
X_INDEX = {name: i for i, name in enumerate(ABI)}

# Registers whose values depend on where code, data and the stack live: never compared with RARS.
LAYOUT_DEPENDENT = frozenset((0, 1, 2, 3, 4, 27))  # zero ra sp gp tp s11
# Random instructions only write these. s7..s11 are reserved: s7 checksum, s8 fcsr copy,
# s9/s10 loop counters, s11 buffer pointer.
INT_POOL = (
    "t0", "t1", "t2", "t3", "t4", "t5", "t6",
    "s0", "s1", "s2", "s3", "s4", "s5", "s6",
    "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
)  # fmt: skip
LOOP_COUNTERS = ("s10", "s9")
ALL_F = list(range(32))

WORDS = 64
ALL_WORDS = range(WORDS)
FP_WORDS = range(32)  # flw source; never stored to while RARS is the reference
ADDEND_WORDS = range(28, 32)  # while RARS is the reference, only fused-op addends load these
SCRATCH_WORDS = range(32, 64)  # every store lands here while RARS is the reference

R_OPS = ("add", "sub", "sll", "slt", "sltu", "xor", "srl", "sra", "or", "and")
I_OPS = ("addi", "slti", "sltiu", "xori", "ori", "andi")
M_OPS = ("mul", "mulh", "mulhsu", "mulhu", "div", "divu", "rem", "remu")
LOADS = (("lw", 4), ("lh", 2), ("lhu", 2), ("lb", 1), ("lbu", 1))
STORES = (("sw", 4), ("sh", 2), ("sb", 1))
BRANCH2 = ("beq", "bne", "blt", "bge", "bltu", "bgeu", "bgt", "ble", "bgtu", "bleu")
BRANCH1 = ("beqz", "bnez", "blez", "bgez", "bltz", "bgtz")
RMS = ("rne", "rtz", "rdn", "rup", "rmm")
CSRS = ("fflags", "frm", "fcsr")

QNAN = 0x7FC00000
# FP bit patterns without a non-canonical NaN.
CLEAN_SPECIALS = (
    QNAN,
    0x7F800000, 0xFF800000,  # +-inf
    0x00000000, 0x80000000,  # +-0
    0x00000001, 0x807FFFFF, 0x00800000,  # subnormals, smallest normal
    0x7F7FFFFF, 0xFF7FFFFF,  # +-FLT_MAX
    0x3F800000, 0xBFC00000, 0x3DCCCCCD,  # 1.0, -1.5, 0.1
    0x4F000000, 0xCF000000, 0x4F800000,  # 2^31, -2^31, 2^32
    0x40200000, 0xC0200000, 0x3F000000, 0xBF000000,  # +-2.5, +-0.5
    0x4B800001, 0x4EFFFFFF,  # 16777218, 2147483520
)  # fmt: skip
# Signalling NaNs, negative NaNs and NaNs with a payload.
DIRTY_SPECIALS = (0x7F800001, 0x7FA00000, 0xFFC00000, 0x7FC12345, 0xFFFFFFFF)
INT_SPECIALS = (
    0x00000000, 0x00000001, 0x00000002, 0xFFFFFFFF, 0x7FFFFFFF, 0x80000000,
    0x0000FFFF, 0x00008000, 0x000000FF, 0x00000080, 0xFFFF8000, 0x12345678,
)  # fmt: skip


def f32_bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def is_nan(bits: int) -> bool:
    return (bits & 0x7F800000) == 0x7F800000 and (bits & 0x007FFFFF) != 0


def is_finite(bits: int) -> bool:
    return (bits & 0x7F800000) != 0x7F800000


def exponent_of(bits: int) -> int:
    return bits >> 23 & 0xFF


def random_addend(rng: random.Random) -> int:
    """A fused op's addend while RARS is the reference: moderate, nonzero, long random mantissa.

    Nothing else loads these words, so no product can cancel the addend exactly, and the result
    stays far from overflow and underflow. In those cases RARS gets the sign or flags wrong.
    """
    sign = rng.getrandbits(1) << 31
    return sign | rng.randint(100, 154) << 23 | rng.getrandbits(23) | 1


def random_float(rng: random.Random, safe: bool) -> int:
    r = rng.random()
    if r < 0.25:
        return f32_bits(rng.randint(-40, 40) / 2)  # small integers and halves
    sign = rng.getrandbits(1) << 31
    if r < 0.7:
        exponent = rng.randint(112, 150)  # roughly 2^-15 .. 2^23
    elif r < 0.9:
        exponent = rng.randint(1, 253 if safe else 254)
    else:
        exponent = 0  # subnormal
    return sign | exponent << 23 | rng.getrandbits(23)


def rars_safe(word: int) -> int:
    """Map an FP-region word to one RARS handles like the spec (see the module docstring)."""
    if is_nan(word):
        return QNAN
    if exponent_of(word) == 254:
        return word - 0x00800000  # |x| >= 2^127: rounding can carry into overflow; halve it
    if word & 0x7FFFFFFF == 0x00800000:
        return word | 1  # smallest normal: results just below it round up to it
    return word


class Generator:
    """Builds one random program. `safe` keeps it inside what RARS 1.6 models correctly.

    While safe, it tracks for every FP register whether it may hold a non-canonical NaN
    (`dirty`) and whether it certainly holds a finite value (`finite`). Arithmetic reads only
    clean registers and the fused ops only finite ones. At a forward branch's join the two
    paths are merged. A loop declares up front which FP registers its body may write, and those
    start the body as unknown, so the tracking holds for every iteration.
    """

    def __init__(self, rng: random.Random, length: int, safe: bool) -> None:
        self.rng = rng
        self.length = length
        self.safe = safe
        self.lines: list[str] = []
        self.label_count = 0
        self.dirty = [False] * 32
        self.finite = [True] * 32
        self.recent_x: list[str] = []
        self.recent_f: list[int] = []
        self.fp_writable: list[int] | None = None
        self.loop_depth = 0
        self.in_call = False
        self.words = self.make_data()
        self.fp_words = list(range(ADDEND_WORDS.start) if safe else FP_WORDS)
        self.finite_words = [i for i in self.fp_words if is_finite(self.words[i])]

    # ----------------------------------------------------------------------------- data

    def make_data(self) -> list[int]:
        rng = self.rng
        words = []
        for i in ALL_WORDS:
            r = rng.random()
            if r < 0.3:
                word = rng.choice(CLEAN_SPECIALS)
            elif r < 0.65:
                word = random_float(rng, self.safe)
            elif r < 0.85:
                word = rng.getrandbits(32)
            else:
                word = rng.choice(INT_SPECIALS)
            if (not self.safe or i in SCRATCH_WORDS) and rng.random() < 0.12:
                word = rng.choice(DIRTY_SPECIALS)
            if self.safe and i in FP_WORDS:
                word = rars_safe(word)
            words.append(word)
        if self.safe:
            for i in ADDEND_WORDS:
                words[i] = random_addend(rng)
        if not any(is_finite(words[i]) for i in range(ADDEND_WORDS.start)):
            words[0] = 0x3F800000
        return words

    def data_lines(self) -> list[str]:
        lines = [".data", "buf:"]
        for i in range(0, WORDS, 8):
            lines.append("    .word " + ", ".join(f"0x{w:08x}" for w in self.words[i : i + 8]))
        return lines

    # ----------------------------------------------------------------------------- output

    def emit(self, text: str) -> None:
        if self.rng.random() < 0.08:
            text = text.replace(", ", ",")
        self.lines.append("    " + text)

    def new_label(self) -> str:
        self.label_count += 1
        return f"L{self.label_count}"

    def place(self, label: str) -> None:
        self.lines.append(f"{label}:")

    def xn(self, reg: str) -> str:
        return f"x{X_INDEX[reg]}" if self.rng.random() < 0.08 else reg

    def fn(self, idx: int) -> str:
        return FABI[idx] if self.rng.random() < 0.3 else f"f{idx}"

    # ----------------------------------------------------------------------------- registers

    def int_dst(self, avoid: str | None = None) -> str:
        if self.recent_x and self.rng.random() < 0.15:
            reg = self.rng.choice(self.recent_x[-3:])
            if reg != avoid:
                return reg
        return self.rng.choice([r for r in INT_POOL if r != avoid])

    def int_src(self) -> str:
        r = self.rng.random()
        if self.recent_x and r < 0.55:
            return self.rng.choice(self.recent_x[-4:])
        if r < 0.62:
            return "zero"
        return self.rng.choice(INT_POOL)

    def wrote_x(self, reg: str) -> None:
        self.recent_x.append(reg)
        del self.recent_x[:-8]

    def fp_ok(self, idx: int, need: str) -> bool:
        if not self.safe or need == "any":
            return True
        if need == "clean":
            return not self.dirty[idx]
        return self.finite[idx]

    def fp_dst(self, exclude: int | None = None) -> int:
        pool = self.fp_writable if self.fp_writable is not None else ALL_F
        pool = [f for f in pool if f != exclude]
        if self.recent_f and self.rng.random() < 0.2:
            candidates = [f for f in self.recent_f[-3:] if f in pool]
            if candidates:
                return self.rng.choice(candidates)
        return self.rng.choice(pool)

    def fp_src(self, need: str = "any", exclude: int | None = None) -> int:
        def ok(f: int) -> bool:
            return f != exclude and self.fp_ok(f, need)

        recent = [f for f in self.recent_f[-4:] if ok(f)]
        if recent and self.rng.random() < 0.55:
            return self.rng.choice(recent)
        candidates = [f for f in ALL_F if ok(f)]
        if candidates:
            return self.rng.choice(candidates)
        return self.make_finite(exclude)

    def set_f(self, idx: int, dirty: bool, finite: bool) -> None:
        self.dirty[idx] = dirty
        self.finite[idx] = finite
        self.recent_f.append(idx)
        del self.recent_f[:-8]

    def make_finite(self, exclude: int | None = None) -> int:
        """Write a value that is certainly finite into a writable FP register."""
        dst = self.fp_dst(exclude)
        if self.rng.random() < 0.5:
            word = self.rng.choice(self.finite_words)
            self.emit(f"flw {self.fn(dst)}, {4 * word}(s11)")
        else:
            self.emit(f"fcvt.s.w {self.fn(dst)}, {self.xn(self.int_src())}{self.rm()}")
        self.set_f(dst, dirty=False, finite=True)
        return dst

    def snapshot(self) -> tuple[list[bool], list[bool]]:
        return self.dirty[:], self.finite[:]

    def merge(self, snap: tuple[list[bool], list[bool]]) -> None:
        self.dirty = [a or b for a, b in zip(self.dirty, snap[0], strict=True)]
        self.finite = [a and b for a, b in zip(self.finite, snap[1], strict=True)]

    def restore(self, snap: tuple[list[bool], list[bool]]) -> None:
        self.dirty, self.finite = snap[0][:], snap[1][:]

    # ----------------------------------------------------------------------------- operands

    def rm(self) -> str:
        r = self.rng.random()
        if r < 0.5:
            return ""
        if r < 0.55:
            return ", dyn"
        return ", " + self.rng.choice(RMS)

    def conv_rm(self) -> str:
        if self.safe:
            return ", " + self.rng.choice(("rtz", "rdn", "rup", "rmm"))
        return self.rm()

    def imm12(self) -> int:
        r = self.rng.random()
        if r < 0.4:
            return self.rng.randint(-16, 16)
        if r < 0.55:
            return self.rng.choice((-2048, 2047, -1, 0, 1, 255, -256, 1024))
        return self.rng.randint(-2048, 2047)

    def imm32(self) -> str:
        r = self.rng.random()
        if r < 0.3:
            value = self.rng.choice(INT_SPECIALS)
        elif r < 0.5:
            value = self.rng.randint(-100, 100) & 0xFFFFFFFF
        else:
            value = self.rng.getrandbits(32)
        if self.rng.random() < 0.5:
            return f"0x{value:08x}"
        return str(value - (1 << 32) if value & 0x80000000 else value)

    def offset(self, size: int, words: range) -> int:
        low, high = words.start * 4, words.stop * 4 - size
        if not self.safe and self.rng.random() < 0.2:
            return self.rng.randint(low, high)  # possibly misaligned
        return self.rng.randrange(low, high + 1, size)

    def mem(self, off: int) -> str:
        if off == 0 and self.rng.random() < 0.5:
            return "(s11)"
        return f"{off}(s11)"

    def store_words(self) -> range:
        return SCRATCH_WORDS if self.safe else ALL_WORDS

    # ----------------------------------------------------------------------------- integer ops

    def op_alu(self) -> None:
        rng = self.rng
        r = rng.random()
        rd = self.int_dst()
        if r < 0.35:
            op = rng.choice(R_OPS)
            self.emit(f"{op} {self.xn(rd)}, {self.xn(self.int_src())}, {self.xn(self.int_src())}")
        elif r < 0.6:
            op = rng.choice(I_OPS)
            self.emit(f"{op} {self.xn(rd)}, {self.xn(self.int_src())}, {self.imm12()}")
        elif r < 0.72:
            op = rng.choice(("slli", "srli", "srai"))
            shamt = rng.choice((0, 1, 31, rng.randint(0, 31)))
            self.emit(f"{op} {self.xn(rd)}, {self.xn(self.int_src())}, {shamt}")
        elif r < 0.78:
            self.emit(f"lui {self.xn(rd)}, 0x{rng.getrandbits(20):05x}")
        elif r < 0.9:
            self.emit(f"li {self.xn(rd)}, {self.imm32()}")
        else:
            op = rng.choice(("mv", "not", "neg", "seqz", "snez", "sltz", "sgtz"))
            self.emit(f"{op} {self.xn(rd)}, {self.xn(self.int_src())}")
        self.wrote_x(rd)

    def op_muldiv(self) -> None:
        rng = self.rng
        op = rng.choice(M_OPS)
        a, b = self.int_src(), self.int_src()
        r = rng.random()
        if op in ("div", "divu", "rem", "remu") and r < 0.2:
            b = self.int_dst()
            self.emit(f"li {b}, 0")
            self.wrote_x(b)
        elif op in ("div", "rem", "mulh", "mulhsu") and r < 0.35:
            a = self.int_dst()
            self.emit(f"li {a}, -2147483648")
            self.wrote_x(a)
            b = self.int_dst(avoid=a)
            self.emit(f"li {b}, -1")
            self.wrote_x(b)
        rd = self.int_dst()
        self.emit(f"{op} {self.xn(rd)}, {self.xn(a)}, {self.xn(b)}")
        self.wrote_x(rd)

    def op_load(self) -> None:
        op, size = self.rng.choice(LOADS)
        rd = self.int_dst()
        self.emit(f"{op} {self.xn(rd)}, {self.mem(self.offset(size, ALL_WORDS))}")
        self.wrote_x(rd)

    def op_store(self) -> None:
        op, size = self.rng.choice(STORES)
        off = self.offset(size, self.store_words())
        self.emit(f"{op} {self.xn(self.int_src())}, {self.mem(off)}")

    def op_stack(self) -> None:
        """Push two registers and pop them back (rvsim-only programs)."""
        a, b = self.int_src(), self.int_src()
        self.emit("addi sp, sp, -16")
        self.emit(f"sw {a}, 12(sp)")
        self.emit(f"sw {b}, 8(sp)")
        rd = self.int_dst()
        rd2 = self.int_dst(avoid=rd)
        self.emit(f"lw {rd}, 12(sp)")
        self.emit(f"lw {rd2}, 8(sp)")
        self.emit("addi sp, sp, 16")
        self.wrote_x(rd)
        self.wrote_x(rd2)

    def op_csr(self) -> None:
        rng = self.rng
        kind = rng.randrange(12)
        rd = self.int_dst()
        if kind == 0:
            self.emit(f"{rng.choice(('frflags', 'frrm', 'frcsr'))} {self.xn(rd)}")
        elif kind == 1:
            self.emit(f"csrr {self.xn(rd)}, {rng.choice(CSRS)}")
        elif kind in (2, 3, 4):
            # Written values always keep frm a valid rounding mode (0-4).
            frm, flags = rng.randint(0, 4), rng.randint(0, 31)
            name, value = (("fsrm", frm), ("fsflags", flags), ("fscsr", frm << 5 | flags))[kind - 2]
            tmp = self.int_dst(avoid=rd)
            self.emit(f"li {tmp}, {value}")
            self.wrote_x(tmp)
            if rng.random() < 0.5:
                self.emit(f"{name} {self.xn(tmp)}")
            else:
                self.emit(f"{name} {self.xn(rd)}, {self.xn(tmp)}")
        elif kind == 5:
            self.emit(f"csrrw {self.xn(rd)}, fflags, {self.xn(self.int_src())}")
        elif kind == 6:
            self.emit(f"csrrs {self.xn(rd)}, fflags, {self.xn(self.int_src())}")
        elif kind == 7:
            # Clearing bits can only lower frm, so it stays valid.
            self.emit(f"csrrc {self.xn(rd)}, {rng.choice(CSRS)}, {self.xn(self.int_src())}")
        elif kind == 8:
            self.emit(f"csrrs {self.xn(rd)}, {rng.choice(CSRS)}, zero")
        elif kind == 9:
            op, csr, top = rng.choice(
                (
                    ("csrwi", "fflags", 31),
                    ("csrwi", "frm", 4),
                    ("csrwi", "fcsr", 31),
                    ("csrsi", "fflags", 31),
                    ("csrsi", "fcsr", 31),
                    ("csrci", "fflags", 31),
                    ("csrci", "frm", 7),
                    ("csrci", "fcsr", 31),
                )
            )
            self.emit(f"{op} {csr}, {rng.randint(0, top)}")
            return
        elif kind == 10:
            op, csr, top = rng.choice(
                (
                    ("csrrwi", "frm", 4),
                    ("csrrwi", "fflags", 31),
                    ("csrrwi", "fcsr", 31),
                    ("csrrsi", "fflags", 31),
                    ("csrrsi", "fcsr", 31),
                    ("csrrci", "frm", 7),
                    ("csrrci", "fflags", 31),
                    ("csrrci", "fcsr", 31),
                )
            )
            self.emit(f"{op} {self.xn(rd)}, {csr}, {rng.randint(0, top)}")
        else:
            # rd = x0. (RARS spells the csrw/csrs/csrc pseudos with the operands swapped,
            # so the real instructions are used instead.)
            op, csr = rng.choice(
                (("csrrw", "fflags"), ("csrrs", "fflags"), ("csrrc", rng.choice(CSRS)))
            )
            self.emit(f"{op} {self.xn('zero')}, {csr}, {self.xn(self.int_src())}")
            return
        self.wrote_x(rd)

    def op_print(self) -> None:
        rng = self.rng
        code = rng.choice((1, 34, 36, 35, 11, 2))
        if code == 2 and self.fp_writable is not None and 10 not in self.fp_writable:
            code = 1
        if code == 2:
            src = self.fp_src()
            self.emit(f"fmv.s fa0, {self.fn(src)}")
            self.set_f(10, self.dirty[src], self.finite[src])
        elif code == 11:
            self.emit("li a0, 10")
        else:
            self.emit(f"mv a0, {self.xn(self.int_src())}")
        self.emit(f"li a7, {code}")
        self.emit("ecall")
        self.wrote_x("a0")
        self.wrote_x("a7")

    # ----------------------------------------------------------------------------- FP ops

    def op_flw(self) -> None:
        dst = self.fp_dst()
        if self.safe and self.rng.random() < 0.75:
            word = self.rng.choice(self.fp_words)
            off, dirty, finite = 4 * word, False, is_finite(self.words[word])
        else:
            off, dirty, finite = self.offset(4, self.store_words()), True, False
        self.emit(f"flw {self.fn(dst)}, {self.mem(off)}")
        self.set_f(dst, dirty, finite)

    def op_fsw(self) -> None:
        src = self.fp_src()
        self.emit(f"fsw {self.fn(src)}, {self.mem(self.offset(4, self.store_words()))}")

    def op_farith(self) -> None:
        op = self.rng.choice(
            ("fadd.s", "fadd.s", "fsub.s", "fmul.s", "fmul.s", "fdiv.s", "fsqrt.s")
        )
        srcs = [self.fp_src("clean")]
        if op != "fsqrt.s":
            srcs.append(self.fp_src("clean"))
        dst = self.fp_dst()
        operands = ", ".join(self.fn(s) for s in srcs)
        self.emit(f"{op} {self.fn(dst)}, {operands}{self.rm()}")
        self.set_f(dst, dirty=False, finite=False)

    def op_fma(self) -> None:
        op = self.rng.choice(("fmadd.s", "fmsub.s", "fnmadd.s", "fnmsub.s"))
        if self.safe:
            addend = self.fp_dst()
            word = self.rng.choice(ADDEND_WORDS)
            self.emit(f"flw {self.fn(addend)}, {4 * word}(s11)")
            self.set_f(addend, dirty=False, finite=True)
            a = self.fp_src("finite", exclude=addend)
            b = self.fp_src("finite", exclude=addend)
            srcs = [a, b, addend]
        else:
            srcs = [self.fp_src() for _ in range(3)]
        dst = self.fp_dst()
        operands = ", ".join(self.fn(s) for s in srcs)
        self.emit(f"{op} {self.fn(dst)}, {operands}{self.rm()}")
        self.set_f(dst, dirty=False, finite=False)
        if self.safe:
            self.finite[addend] = False  # keep the addend out of later fused ops' products

    def op_fsign(self) -> None:
        unary = ("fmv.s", "fneg.s", "fabs.s")
        op = self.rng.choice(("fmin.s", "fmax.s", "fsgnj.s", "fsgnjn.s", "fsgnjx.s", *unary))
        a = self.fp_src()
        b = a if op in unary else self.fp_src()
        if op in ("fmin.s", "fmax.s"):
            # Either the non-NaN operand or the canonical NaN.
            dirty, finite = False, self.finite[a] and self.finite[b]
        else:
            base = {"fmv.s": "fsgnj.s", "fneg.s": "fsgnjn.s", "fabs.s": "fsgnjx.s"}.get(op, op)
            if a == b and base in ("fsgnj.s", "fsgnjx.s"):
                dirty = self.dirty[a]  # copy or |x|: the canonical NaN stays canonical
            else:
                dirty = self.dirty[a] or not self.finite[a]  # may flip a NaN's sign
            finite = self.finite[a]
        dst = self.fp_dst()
        if op in unary:
            self.emit(f"{op} {self.fn(dst)}, {self.fn(a)}")
        else:
            self.emit(f"{op} {self.fn(dst)}, {self.fn(a)}, {self.fn(b)}")
        self.set_f(dst, dirty, finite)

    def op_fcmp(self) -> None:
        op = self.rng.choice(("feq.s", "flt.s", "fle.s", "fclass.s"))
        # RARS answers flt/fle wrongly when the first operand is infinite.
        a = self.fp_src("finite" if op in ("flt.s", "fle.s") else "any")
        rd = self.int_dst()
        if op == "fclass.s":
            self.emit(f"fclass.s {self.xn(rd)}, {self.fn(a)}")
        else:
            self.emit(f"{op} {self.xn(rd)}, {self.fn(a)}, {self.fn(self.fp_src())}")
        self.wrote_x(rd)

    def op_fconv(self) -> None:
        kind = self.rng.choice(("w", "wu", "s.w", "s.wu", "x.w", "w.x"))
        if kind in ("w", "wu"):
            src = self.fp_src()
            if kind == "wu" and self.safe:
                tmp = self.fp_dst()
                self.emit(f"fabs.s {self.fn(tmp)}, {self.fn(src)}")
                self.set_f(tmp, self.dirty[src], self.finite[src])
                src = tmp
            rd = self.int_dst()
            self.emit(f"fcvt.{kind}.s {self.xn(rd)}, {self.fn(src)}{self.conv_rm()}")
            self.wrote_x(rd)
        elif kind in ("s.w", "s.wu"):
            dst = self.fp_dst()
            self.emit(f"fcvt.{kind} {self.fn(dst)}, {self.xn(self.int_src())}{self.rm()}")
            self.set_f(dst, dirty=False, finite=True)
        elif kind == "x.w":
            src = self.fp_src()
            rd = self.int_dst()
            self.emit(f"fmv.x.w {self.xn(rd)}, {self.fn(src)}")
            self.wrote_x(rd)
        else:
            dst = self.fp_dst()
            self.emit(f"fmv.w.x {self.fn(dst)}, {self.xn(self.int_src())}")
            self.set_f(dst, dirty=True, finite=False)

    def op_hazard(self) -> None:
        """Short sequences aimed at the pipeline's hazard and forwarding logic."""
        rng = self.rng
        kind = rng.randrange(8)
        if kind == 0:  # integer load-use
            rd = self.int_dst()
            self.emit(f"lw {self.xn(rd)}, {4 * rng.choice(ALL_WORDS)}(s11)")
            self.wrote_x(rd)
            rd2 = self.int_dst()
            other = self.int_src()
            self.emit(f"{rng.choice(R_OPS)} {self.xn(rd2)}, {self.xn(rd)}, {self.xn(other)}")
            self.wrote_x(rd2)
        elif kind == 1:  # FP load-use
            dst = self.fp_dst()
            self.emit(f"flw {self.fn(dst)}, {4 * rng.choice(self.finite_words)}(s11)")
            self.set_f(dst, dirty=False, finite=True)
            other = self.fp_src("clean")
            out = self.fp_dst()
            self.emit(f"fadd.s {self.fn(out)}, {self.fn(dst)}, {self.fn(other)}{self.rm()}")
            self.set_f(out, dirty=False, finite=False)
        elif kind == 2:  # long-latency producer followed by a consumer
            a, b = self.fp_src("clean"), self.fp_src("clean")
            dst = self.fp_dst()
            if rng.random() < 0.5:
                self.emit(f"fdiv.s {self.fn(dst)}, {self.fn(a)}, {self.fn(b)}{self.rm()}")
            else:
                self.emit(f"fsqrt.s {self.fn(dst)}, {self.fn(a)}{self.rm()}")
            self.set_f(dst, dirty=False, finite=False)
            other = self.fp_src("clean")
            out = self.fp_dst()
            self.emit(f"fmul.s {self.fn(out)}, {self.fn(dst)}, {self.fn(other)}")
            self.set_f(out, dirty=False, finite=False)
        elif kind == 3:  # WAW: a slow write then a fast write of the same register
            a, b = self.fp_src("clean"), self.fp_src("clean")
            dst = self.fp_dst()
            self.emit(f"fdiv.s {self.fn(dst)}, {self.fn(a)}, {self.fn(b)}")
            self.set_f(dst, dirty=False, finite=False)
            c, d = self.fp_src("clean"), self.fp_src("clean")
            self.emit(f"fadd.s {self.fn(dst)}, {self.fn(c)}, {self.fn(d)}")
            self.set_f(dst, dirty=False, finite=False)
        elif kind == 4:  # multi-cycle integer op followed by a consumer
            a, b = self.int_src(), self.int_src()
            rd = self.int_dst()
            op = rng.choice(("div", "divu", "rem", "remu", "mul", "mulhu"))
            self.emit(f"{op} {self.xn(rd)}, {self.xn(a)}, {self.xn(b)}")
            self.wrote_x(rd)
            rd2 = self.int_dst()
            self.emit(f"add {self.xn(rd2)}, {self.xn(rd)}, {self.xn(rd)}")
            self.wrote_x(rd2)
        elif kind == 5:  # store then load of the same word
            off = 4 * rng.choice(self.store_words())
            self.emit(f"sw {self.xn(self.int_src())}, {off}(s11)")
            rd = self.int_dst()
            self.emit(f"lw {self.xn(rd)}, {off}(s11)")
            self.wrote_x(rd)
        elif kind == 6:  # fflags read right after a slow FP op
            a, b = self.fp_src("clean"), self.fp_src("clean")
            dst = self.fp_dst()
            self.emit(f"fdiv.s {self.fn(dst)}, {self.fn(a)}, {self.fn(b)}{self.rm()}")
            self.set_f(dst, dirty=False, finite=False)
            rd = self.int_dst()
            self.emit(f"frflags {self.xn(rd)}")
            self.wrote_x(rd)
        else:  # rounding-mode write followed by a dynamic-rounding op
            tmp = self.int_dst()
            self.emit(f"li {tmp}, {rng.randint(0, 4)}")
            self.wrote_x(tmp)
            self.emit(f"fsrm {self.xn(tmp)}")
            a, b = self.fp_src("clean"), self.fp_src("clean")
            dst = self.fp_dst()
            self.emit(f"fdiv.s {self.fn(dst)}, {self.fn(a)}, {self.fn(b)}")
            self.set_f(dst, dirty=False, finite=False)

    # ----------------------------------------------------------------------------- control flow

    def blk_branch(self, budget: int, depth: int) -> int:
        """Forward branch over a block."""
        rng = self.rng
        target = self.new_label()
        if rng.random() < 0.35:
            self.emit(f"{rng.choice(BRANCH1)} {self.xn(self.int_src())}, {target}")
        else:
            a, b = self.int_src(), self.int_src()
            self.emit(f"{rng.choice(BRANCH2)} {self.xn(a)}, {self.xn(b)}, {target}")
        snap = self.snapshot()
        used = self.block(rng.randint(1, min(6, budget)), depth + 1)
        self.place(target)
        self.merge(snap)
        return used + 1

    def blk_skip(self, budget: int, depth: int) -> int:
        """Jump over a block that never runs."""
        target = self.new_label()
        self.emit(f"j {target}")
        snap = self.snapshot()
        recent = self.recent_x[:], self.recent_f[:]
        used = self.block(self.rng.randint(1, min(4, budget)), depth + 1)
        self.place(target)
        self.restore(snap)
        self.recent_x, self.recent_f = recent
        return used + 1

    def blk_loop(self, budget: int, depth: int) -> int:
        """Counted loop (1-8 iterations); the body may write only the FP registers it declares."""
        rng = self.rng
        counter = LOOP_COUNTERS[self.loop_depth]
        self.emit(f"li {counter}, {rng.randint(1, 8)}")
        outer = self.fp_writable
        pool = outer if outer is not None else ALL_F
        writable = sorted(rng.sample(pool, min(len(pool), rng.randint(3, 8))))
        self.fp_writable = writable
        for f in writable:
            self.dirty[f], self.finite[f] = True, False
        head = self.new_label()
        self.place(head)
        self.loop_depth += 1
        used = self.block(rng.randint(2, min(8, budget)), depth + 1)
        self.loop_depth -= 1
        self.emit(f"addi {counter}, {counter}, -1")
        self.emit(f"bnez {counter}, {head}")
        self.fp_writable = outer
        return used + 2

    def blk_call(self, budget: int, depth: int) -> int:
        """Call a function placed inline (rvsim-only programs: ra holds an address)."""
        func, after = self.new_label(), self.new_label()
        self.emit(self.rng.choice((f"jal ra, {func}", f"jal {func}", f"call {func}")))
        self.emit(f"j {after}")
        self.place(func)
        self.in_call = True
        used = self.block(self.rng.randint(1, min(6, budget)), depth + 1)
        self.in_call = False
        self.emit("ret")
        self.place(after)
        return used + 2

    def menu(self, left: int, depth: int) -> list[tuple[str, int]]:
        items = [
            ("op_alu", 14),
            ("op_muldiv", 5),
            ("op_load", 5),
            ("op_store", 4),
            ("op_flw", 4),
            ("op_fsw", 2),
            ("op_farith", 9),
            ("op_fma", 3),
            ("op_fsign", 4),
            ("op_fcmp", 3),
            ("op_fconv", 5),
            ("op_csr", 3),
            ("op_hazard", 5),
            ("op_print", 1),
        ]
        if left >= 3 and depth < 3:
            items += [("blk_branch", 4), ("blk_skip", 1)]
            if self.loop_depth < len(LOOP_COUNTERS):
                items.append(("blk_loop", 3 if self.loop_depth == 0 else 1))
            if not self.safe and not self.in_call:
                items.append(("blk_call", 1))
        if not self.safe:
            items.append(("op_stack", 1))
        return items

    def block(self, budget: int, depth: int) -> int:
        used = 0
        while used < budget:
            left = budget - used
            names, weights = zip(*self.menu(left, depth), strict=True)
            name = self.rng.choices(names, weights)[0]
            if name.startswith("blk_"):
                used += getattr(self, name)(left, depth)
            else:
                getattr(self, name)()
                used += 1
        return used

    # ----------------------------------------------------------------------------- program

    def program(self, header: str) -> str:
        rng = self.rng
        self.lines += [f"# {header}", ".text", "main:"]
        self.emit("la s11, buf")
        for reg in rng.sample(INT_POOL, 8):
            self.emit(f"li {reg}, {self.imm32()}")
            self.wrote_x(reg)
        # Every FP register gets a value before anything reads it (RARS NaN-boxing).
        for f in ALL_F:
            if rng.random() < 0.75:
                word = rng.choice(self.fp_words if self.safe else ALL_WORDS)
                bits = self.words[word]
                self.emit(f"flw {self.fn(f)}, {4 * word}(s11)")
                self.set_f(f, is_nan(bits) and bits != QNAN, is_finite(bits))
            else:
                self.emit(f"fcvt.s.w {self.fn(f)}, {self.xn(self.int_src())}")
                self.set_f(f, dirty=False, finite=True)
        self.block(self.length, 0)
        self.epilogue()
        self.lines.append("")
        self.lines += self.data_lines()
        return "\n".join(self.lines) + "\n"

    def epilogue(self) -> None:
        """Copy fcsr to s8, fold the stored-to words into s7, maybe print, then exit."""
        words = self.store_words()
        loop = self.new_label()
        self.emit("frcsr s8")
        self.emit("li s7, 0")
        if words.start:
            self.emit(f"addi s11, s11, {4 * words.start}")
        self.emit(f"li s10, {len(words)}")
        self.place(loop)
        self.emit("lw t0, 0(s11)")
        self.emit("xor s7, s7, t0")
        self.emit("slli t1, s7, 1")
        self.emit("srli t2, s7, 31")
        self.emit("or s7, t1, t2")
        self.emit("addi s11, s11, 4")
        self.emit("addi s10, s10, -1")
        self.emit(f"bnez s10, {loop}")
        if self.rng.random() < 0.5:
            for reg in self.rng.sample(("s7", "s8", *INT_POOL), 2):
                self.emit(f"mv a0, {reg}")
                self.emit(f"li a7, {self.rng.choice((1, 34, 36))}")
                self.emit("ecall")
                self.emit("li a0, 10")
                self.emit("li a7, 11")
                self.emit("ecall")
        self.emit("li a7, 10")
        self.emit("ecall")


def generate(seed: int, index: int, length: int, safe: bool) -> str:
    rng = random.Random(f"{seed}:{index}")
    mode = "rars-safe" if safe else "rvsim-only"
    header = f"rvfuzz seed={seed} index={index} length={length} mode={mode}"
    return Generator(rng, length, safe).program(header)


# --------------------------------------------------------------------------------- running


@dataclass
class State:
    """Final architectural state reported by one run (RARS or rvsim)."""

    error: str | None = None
    output: str = ""
    x: list[int] = field(default_factory=lambda: [0] * 32)
    f: list[int] = field(default_factory=lambda: [0] * 32)
    fcsr: int = 0
    pc: int | None = None
    status: str | None = None
    instret: int | None = None
    raw: str = ""


RARS_REGS = [ABI[i] for i in range(32) if i not in LAYOUT_DEPENDENT]
RARS_REGS += [f"f{i}" for i in range(32)] + ["fcsr"]
RARS_LINE = re.compile(r"^(\S+)\t0x([0-9a-f]{8})$", re.MULTILINE)

REG_HEADER = re.compile(r"\n-+ registers -+\n")
FP_HEADER = re.compile(r"^-+ fp registers -+$", re.MULTILINE)
XREG = re.compile(r"x(\d+)\s*/\S+?\s*=0x([0-9a-f]{8})")
FREG = re.compile(r"f(\d+)\s*/\S+?\s*=0x([0-9a-f]{8})")
PC_LINE = re.compile(r"^pc = 0x([0-9a-f]{8})$", re.MULTILINE)
STATUS_LINE = re.compile(r"^status = (\S+)\s+cycles = (\d+)", re.MULTILINE)
FCSR_LINE = re.compile(r"fcsr = 0x([0-9a-f]{8})")
INSTRET_LINE = re.compile(r"instructions retired = (\d+)")


def run_rars(jar: Path, prog: Path) -> State:
    cmd = ["java", "-Djava.awt.headless=true", "-jar", str(jar), "nc", "me", "sm", "ae2", "se3"]
    cmd += [str(RARS_MAX_STEPS), *RARS_REGS, str(prog)]
    try:
        proc = subprocess.run(
            cmd, check=False, capture_output=True, text=True, errors="replace", timeout=RARS_TIMEOUT
        )
    except subprocess.TimeoutExpired:
        return State(error="RARS timed out")
    state = State(
        output=proc.stdout, raw=f"--- stdout ---\n{proc.stdout}\n--- stderr ---\n{proc.stderr}"
    )
    if proc.returncode == 2:
        state.error = "RARS: assembly error"
    elif proc.returncode == 3:
        state.error = "RARS: runtime error"
    elif proc.returncode != 0:
        state.error = f"RARS exited with status {proc.returncode}"
    elif "maximum step limit" in proc.stderr:
        state.error = "RARS hit its step limit"
    elif "terminated by calling exit" not in proc.stderr:
        state.error = "RARS did not reach the exit syscall"
    if state.error:
        return state
    values = dict(RARS_LINE.findall(proc.stderr))
    missing = [name for name in RARS_REGS if name not in values]
    if missing:
        state.error = f"RARS did not report {', '.join(missing)}"
        return state
    for i in range(32):
        if i not in LAYOUT_DEPENDENT:
            state.x[i] = int(values[ABI[i]], 16)
        state.f[i] = int(values[f"f{i}"], 16)
    state.fcsr = int(values["fcsr"], 16)
    return state


def parse_rvsim(out: str, state: State) -> State:
    head = REG_HEADER.search(out)
    pc = PC_LINE.search(out)
    status = STATUS_LINE.search(out)
    if not head or not pc or not status:
        state.error = "could not parse rvsim output"
        return state
    first_newline = out.find("\n")
    state.output = out[first_newline + 1 : head.start()] if first_newline < head.start() else ""
    xregs = XREG.findall(out[head.end() : pc.start()])
    if len(xregs) != 32:
        state.error = f"rvsim printed {len(xregs)} integer registers"
        return state
    for idx, value in xregs:
        state.x[int(idx)] = int(value, 16)
    state.pc = int(pc.group(1), 16)
    state.status = status.group(1)
    fp_head = FP_HEADER.search(out)
    if fp_head:
        tail = out[fp_head.end() :]
        fregs = FREG.findall(tail)[:32]
        if len(fregs) != 32:
            state.error = f"rvsim printed {len(fregs)} FP registers"
            return state
        for idx, value in fregs:
            state.f[int(idx)] = int(value, 16)
        fcsr = FCSR_LINE.search(tail)
        if fcsr:
            state.fcsr = int(fcsr.group(1), 16)
    instret = INSTRET_LINE.search(out)
    state.instret = int(instret.group(1)) if instret else None
    return state


def run_rvsim(rvsim: Path, prog: Path, args: list[str]) -> State:
    cmd = [str(rvsim), str(prog), "--batch", "--stats", *args]
    try:
        proc = subprocess.run(
            cmd,
            check=False,
            capture_output=True,
            text=True,
            errors="replace",
            timeout=RVSIM_TIMEOUT,
        )
    except subprocess.TimeoutExpired:
        return State(error="rvsim timed out")
    except OSError as exc:
        return State(error=f"rvsim could not run: {exc}")
    state = State(raw=f"--- stdout ---\n{proc.stdout}\n--- stderr ---\n{proc.stderr}")
    if proc.returncode != 0:
        state.error = f"rvsim exited with status {proc.returncode}"
        return state
    return parse_rvsim(proc.stdout, state)


# --------------------------------------------------------------------------------- comparing


def hexw(value: int | None) -> str:
    return "none" if value is None else f"0x{value:08x}"


def text_diff(a: str, b: str, name_a: str, name_b: str) -> str:
    i = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
    lo = max(0, i - 20)
    return f"output differs at char {i}: {name_a} {a[lo : i + 40]!r}, {name_b} {b[lo : i + 40]!r}"


def diff_vs_rars(ref: State, got: State) -> list[str]:
    diffs = []
    if got.status != "ECALL_EXIT":
        diffs.append(f"status {got.status} (RARS reached the exit syscall)")
    for i in range(32):
        if i not in LAYOUT_DEPENDENT and ref.x[i] != got.x[i]:
            diffs.append(f"{ABI[i]}: RARS {hexw(ref.x[i])}, rvsim {hexw(got.x[i])}")
    for i in range(32):
        if ref.f[i] != got.f[i]:
            diffs.append(f"f{i}: RARS {hexw(ref.f[i])}, rvsim {hexw(got.f[i])}")
    if ref.fcsr != got.fcsr:
        diffs.append(f"fcsr: RARS {hexw(ref.fcsr)}, rvsim {hexw(got.fcsr)}")
    if ref.output != got.output:
        diffs.append(text_diff(ref.output, got.output, "RARS", "rvsim"))
    return diffs


def diff_vs_model(ref: State, got: State, ref_name: str) -> list[str]:
    diffs = []
    for label, a, b in (
        ("status", ref.status, got.status),
        ("pc", hexw(ref.pc), hexw(got.pc)),
        ("instructions retired", ref.instret, got.instret),
    ):
        if a != b:
            diffs.append(f"{label}: {ref_name} {a}, this {b}")
    for i in range(32):
        if ref.x[i] != got.x[i]:
            diffs.append(f"{ABI[i]}: {ref_name} {hexw(ref.x[i])}, this {hexw(got.x[i])}")
    for i in range(32):
        if ref.f[i] != got.f[i]:
            diffs.append(f"f{i}: {ref_name} {hexw(ref.f[i])}, this {hexw(got.f[i])}")
    if ref.fcsr != got.fcsr:
        diffs.append(f"fcsr: {ref_name} {hexw(ref.fcsr)}, this {hexw(got.fcsr)}")
    if ref.output != got.output:
        diffs.append(text_diff(ref.output, got.output, ref_name, "this"))
    return diffs


@dataclass
class Options:
    seed: int
    start: int
    count: int
    length: int
    jobs: int
    rvsim: Path
    jar: Path
    use_rars: bool
    keep: Path
    configs: list[tuple[str, list[str]]]
    strict: bool


@dataclass
class CaseResult:
    index: int
    program: str
    problems: dict[str, list[str]]  # config -> differences that count as failures
    quirks: dict[str, list[str]]  # config -> differences only in RARS's unreliable OF/UF bits
    raws: dict[str, str]


FLAG_QUIRK_BITS = 0x06  # OF | UF


def flag_quirk_only(ref: State, got: State) -> bool:
    """True if `got` differs from RARS only in the OF/UF flag bits (see the module docstring)."""
    if ref.f != got.f or ref.output != got.output or got.status != "ECALL_EXIT":
        return False
    if (ref.fcsr ^ got.fcsr) & ~FLAG_QUIRK_BITS:
        return False
    return all(
        not (ref.x[i] ^ got.x[i]) & ~FLAG_QUIRK_BITS for i in range(32) if i not in LAYOUT_DEPENDENT
    )


def all_configs(quick: bool) -> list[tuple[str, list[str]]]:
    configs = [("single", ["--model", "single"])]
    for hazard in ("naive", "forwarding"):
        for bp in ("static-nt", "static-t", "btfn", "1bit", "2bit", "gshare"):
            args = ["--model", "pipeline", "--hazard", hazard, "--bp", bp]
            configs.append((f"pipeline/{hazard}/{bp}", args))
    if quick:
        keep = ("single", "pipeline/forwarding/2bit", "pipeline/naive/static-nt")
        configs = [c for c in configs if c[0] in keep]
    return configs


def run_case(index: int, opts: Options) -> CaseResult:
    program = generate(opts.seed, index, opts.length, opts.use_rars)
    with tempfile.TemporaryDirectory(prefix="rvfuzz-") as tmp:
        prog = Path(tmp) / f"case{index}.s"
        prog.write_text(program)
        rars = run_rars(opts.jar, prog) if opts.use_rars else None
        runs = {name: run_rvsim(opts.rvsim, prog, args) for name, args in opts.configs}
    result = CaseResult(index, program, {}, {}, {})
    if rars is not None and rars.error:
        result.problems["RARS"] = [f"{rars.error} (generator bug: RARS rejected the program)"]
        result.raws["RARS"] = rars.raw
        return result
    ref_name = opts.configs[0][0]
    ref = runs[ref_name]
    for name, state in runs.items():
        if state.error:
            result.problems[name] = [state.error]
            result.raws[name] = state.raw
            continue
        vs_rars = diff_vs_rars(rars, state) if rars is not None else []
        vs_model = diff_vs_model(ref, state, ref_name) if name != ref_name and not ref.error else []
        if vs_rars and not vs_model and not opts.strict and flag_quirk_only(rars, state):
            result.quirks[name] = vs_rars
        elif vs_rars or vs_model:
            result.problems[name] = vs_rars + vs_model
        else:
            continue
        result.raws[name] = state.raw
    if (result.problems or result.quirks) and rars is not None:
        result.raws["RARS"] = rars.raw
    return result


def reproduce_flags(opts: Options) -> str:
    flags = f"--seed {opts.seed}"
    if opts.length != DEFAULT_LENGTH:
        flags += f" --length {opts.length}"
    if not opts.use_rars:
        flags += " --no-rars"
    return flags


def save_failure(opts: Options, result: CaseResult) -> Path:
    opts.keep.mkdir(parents=True, exist_ok=True)
    kind = "case" if result.problems else "quirk"
    stem = opts.keep / f"seed{opts.seed}_{kind}{result.index}"
    stem.with_suffix(".s").write_text(result.program)
    flags = reproduce_flags(opts)
    lines = [
        f"seed {opts.seed}, index {result.index}",
        f"rerun: python3 tests/fuzz.py {flags} --start {result.index} --count 1",
        f"print: python3 tests/fuzz.py {flags} --start {result.index} --emit",
        "",
    ]
    if not result.problems:
        lines += [
            "Only the OF/UF flag bits differ from RARS. RARS raises no OF when rounding carries a",
            "result past FLT_MAX and detects underflow before rounding (the spec says after), so",
            "this is most likely RARS's error. Check the instruction that set the flag.",
            "",
        ]
    for name, diffs in (*result.problems.items(), *result.quirks.items()):
        lines.append(f"[{name}]")
        lines += [f"  {d}" for d in diffs[:40]]
        if len(diffs) > 40:
            lines.append(f"  ... {len(diffs) - 40} more")
        lines.append("")
    for name, raw in result.raws.items():
        lines += [f"=== raw output: {name} ===", raw, ""]
    stem.with_suffix(".txt").write_text("\n".join(lines))
    return stem.with_suffix(".s")


# --------------------------------------------------------------------------------- main

DEFAULT_LENGTH = 100


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__.split("\n\n")[0],
        epilog="See the module docstring for what is compared and why.",
    )
    parser.add_argument("--count", type=int, default=50, help="number of programs (default 50)")
    parser.add_argument("--seed", type=int, default=None, help="base seed (default: random)")
    parser.add_argument("--start", type=int, default=0, help="index of the first program")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="parallel runs")
    parser.add_argument(
        "--length",
        type=int,
        default=DEFAULT_LENGTH,
        help=f"random items per program (default {DEFAULT_LENGTH})",
    )
    parser.add_argument("--rvsim", type=Path, default=REPO / "rvsim", help="simulator binary")
    parser.add_argument("--no-rars", action="store_true", help="compare rvsim configurations only")
    parser.add_argument(
        "--keep",
        type=Path,
        default=REPO / "tests" / "fuzz_failures",
        help="where failing programs and their diffs are saved",
    )
    parser.add_argument(
        "--configs",
        choices=("all", "quick"),
        default="all",
        help="all 13 configurations, or single + forwarding/2bit + naive/static-nt",
    )
    parser.add_argument(
        "--emit", action="store_true", help="print the program for --seed/--start and exit"
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="count mismatches in only the OF/UF flags (suspected RARS quirks) as failures",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    seed = args.seed if args.seed is not None else random.SystemRandom().randrange(1_000_000)
    if args.emit:
        sys.stdout.write(generate(seed, args.start, args.length, safe=not args.no_rars))
        return 0

    jar = Path(os.environ.get("RARS_JAR", DEFAULT_JAR))
    use_rars = not args.no_rars
    if use_rars and (shutil.which("java") is None or not jar.is_file()):
        print(
            f"warning: RARS unavailable (need java and {jar}); comparing rvsim configurations only",
            file=sys.stderr,
        )
        use_rars = False
    rvsim = args.rvsim.resolve()
    if not rvsim.is_file() or not os.access(rvsim, os.X_OK):
        print(f"error: no simulator at {rvsim} (build it with make)", file=sys.stderr)
        return 2

    opts = Options(
        seed=seed,
        start=args.start,
        count=args.count,
        length=args.length,
        jobs=max(1, args.jobs),
        rvsim=rvsim,
        jar=jar,
        use_rars=use_rars,
        keep=args.keep,
        configs=all_configs(args.configs == "quick"),
        strict=args.strict,
    )
    indices = range(opts.start, opts.start + opts.count)
    failures = quirks = generator_bugs = done = 0
    started = time.monotonic()
    with ThreadPoolExecutor(max_workers=opts.jobs) as pool:
        futures = [pool.submit(run_case, i, opts) for i in indices]
        for future in as_completed(futures):
            result = future.result()
            done += 1
            if result.problems:
                failures += 1
                generator_bugs += "RARS" in result.problems
                path = save_failure(opts, result)
                name, diffs = next(iter(result.problems.items()))
                print(f"FAIL seed={seed} index={result.index} [{name}] {diffs[0]}  ({path})")
            elif result.quirks:
                quirks += 1
                path = save_failure(opts, result)
                name, diffs = next(iter(result.quirks.items()))
                print(f"QUIRK seed={seed} index={result.index} [{name}] {diffs[0]}  ({path})")
            if sys.stderr.isatty():
                print(
                    f"\r{done}/{len(indices)} programs, {failures} failing", end="", file=sys.stderr
                )
    if sys.stderr.isatty():
        print(file=sys.stderr)

    elapsed = time.monotonic() - started
    reference = "RARS + single-cycle" if use_rars else "single-cycle"
    summary = (
        f"fuzz: {len(indices)} programs x {len(opts.configs)} configs vs {reference}, "
        f"seed {seed} (indices {indices.start}-{indices.stop - 1}): {failures} failing"
    )
    if generator_bugs:
        summary += f" ({generator_bugs} rejected by RARS)"
    if quirks:
        summary += f", {quirks} with only OF/UF differences (suspected RARS quirks)"
    print(f"{summary}, {elapsed:.1f}s")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
