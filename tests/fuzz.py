#!/usr/bin/env python3
"""Random programs: every model of the simulator must agree.

Each program is generated from (seed, index) and runs under the
single-cycle model and under every hazard unit x branch predictor
combination of the pipeline. With the stall or the forward unit the
pipeline must end in exactly the single-cycle state (every x and f
register, fcsr, pc, status, output), retire as many instructions as the
single-cycle model executes, and its counters must add up
(simlib.counter_problems). Without a hazard unit the results are wrong by
design; those runs must still end in a dump whose counters add up.

The programs mix integer, M and F instructions, loads and stores of every
width (aligned or not), forward branches, counted loops (nested once),
calls to leaf and non-leaf functions, indirect jumps, CSR accesses,
changes of the rounding mode and prints. A few of them end in a fault on
purpose: an invalid dynamic rounding mode or an out-of-bounds access.

Usage:
    python3 tests/fuzz.py                       # 200 programs, seed 1
    python3 tests/fuzz.py --seed 7 --count 2000
    python3 tests/fuzz.py --seed 7 --start 31 --count 1 --emit   # print one program
A failing program is saved in tests/fuzz_failures/.
"""

from __future__ import annotations

import argparse
import random
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import simlib
from run_tests import difference
from simlib import ROOT

FAILURES = ROOT / "tests" / "fuzz_failures"
MAX_CYCLES = 200_000  # far more than any generated program needs

# Registers the generator computes with. ra, sp, gp (the data pointer), a7
# (system call number) and the loop counters s10/s11 have fixed roles.
INT_REGS = [
    "t0", "t1", "t2", "t3", "t4", "t5", "t6", "a0", "a1", "a2", "a3", "a4", "a5", "a6",
    "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9",
]  # fmt: skip
LOOP_COUNTERS = ["s10", "s11"]
FP_REGS = [f"f{i}" for i in range(32)]
DATA_WORDS = 64

INTERESTING_INTS = [
    0,
    1,
    2,
    -1,
    -2,
    0x7FFFFFFF,
    -0x80000000,
    0x7FF,
    -0x800,
    0xFFFF,
    0x10000,
    31,
    32,
]
INTERESTING_FLOATS = [
    0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000,  # 0, 1, inf
    0x7FC00000, 0x7FA00000, 0xFFC12345,  # quiet, signalling, payload NaNs
    0x00000001, 0x007FFFFF, 0x00800000, 0x7F7FFFFF, 0xFF7FFFFF,  # subnormals, limits
    0x3F000000, 0x40200000, 0x3FC00000, 0x4B800000, 0x4B800001, 0xCF000000, 0x4F000000,
    0x3DCCCCCD, 0x41200000, 0xC1200000, 0x33800000, 0x5F000000,
]  # fmt: skip

R_OPS = ["add", "sub", "sll", "slt", "sltu", "xor", "srl", "sra", "or", "and"]
M_OPS = ["mul", "mulh", "mulhsu", "mulhu", "div", "divu", "rem", "remu"]
I_OPS = ["addi", "slti", "sltiu", "xori", "ori", "andi"]
SHIFT_OPS = ["slli", "srli", "srai"]
BRANCHES = ["beq", "bne", "blt", "bge", "bltu", "bgeu"]
LOADS = [("lw", 4), ("lh", 2), ("lhu", 2), ("lb", 1), ("lbu", 1)]
STORES = [("sw", 4), ("sh", 2), ("sb", 1)]
FP_ARITH = ["fadd.s", "fsub.s", "fmul.s", "fdiv.s"]
FP_FUSED = ["fmadd.s", "fmsub.s", "fnmsub.s", "fnmadd.s"]
FP_BITWISE = ["fsgnj.s", "fsgnjn.s", "fsgnjx.s", "fmin.s", "fmax.s"]
FP_COMPARE = ["feq.s", "flt.s", "fle.s"]
ROUNDING = ["rne", "rtz", "rdn", "rup", "rmm"]


class Generator:
    """One random program."""

    def __init__(self, rng: random.Random):
        self.rng = rng
        self.lines: list[str] = []
        self.labels = 0
        self.functions: list[list[str]] = []
        self.faulty = rng.random() < 0.04  # may end in a fault on purpose

    def emit(self, text: str) -> None:
        self.lines.append("    " + text)

    def label(self) -> str:
        self.labels += 1
        return f"L{self.labels}"

    def ireg(self) -> str:
        return self.rng.choice(INT_REGS)

    def src(self) -> str:
        return "x0" if self.rng.random() < 0.05 else self.ireg()

    def freg(self) -> str:
        return self.rng.choice(FP_REGS)

    def rounding(self) -> str:
        """An optional rounding-mode operand: none means dyn (fcsr.frm)."""
        return "" if self.rng.random() < 0.4 else ", " + self.rng.choice(ROUNDING)

    def offset(self, size: int, aligned: bool) -> int:
        limit = DATA_WORDS * 4 - size
        if aligned:
            return self.rng.randrange(0, limit + 1, size)
        return self.rng.randrange(0, limit + 1)

    # ------------------------------------------------------------ one instruction

    def integer_op(self) -> None:
        kind = self.rng.random()
        if kind < 0.35:
            self.emit(f"{self.rng.choice(R_OPS)} {self.ireg()}, {self.src()}, {self.src()}")
        elif kind < 0.55:
            self.emit(f"{self.rng.choice(M_OPS)} {self.ireg()}, {self.src()}, {self.src()}")
        elif kind < 0.80:
            imm = self.rng.choice([self.rng.randint(-2048, 2047), self.rng.randint(-8, 8)])
            self.emit(f"{self.rng.choice(I_OPS)} {self.ireg()}, {self.src()}, {imm}")
        elif kind < 0.90:
            shamt = self.rng.randint(0, 31)
            self.emit(f"{self.rng.choice(SHIFT_OPS)} {self.ireg()}, {self.src()}, {shamt}")
        elif kind < 0.95:
            self.emit(f"lui {self.ireg()}, {self.rng.randint(0, 0xFFFFF)}")
        else:
            value = self.rng.choice([self.rng.choice(INTERESTING_INTS), self.rng.getrandbits(32)])
            self.emit(f"li {self.ireg()}, {value}")

    def memory_op(self) -> None:
        aligned = self.rng.random() < 0.7
        if self.rng.random() < 0.55:
            op, size = self.rng.choice(LOADS)
            self.emit(f"{op} {self.ireg()}, {self.offset(size, aligned)}(gp)")
        else:
            op, size = self.rng.choice(STORES)
            self.emit(f"{op} {self.src()}, {self.offset(size, aligned)}(gp)")

    def fp_op(self) -> None:
        kind = self.rng.random()
        if kind < 0.30:
            op = self.rng.choice(FP_ARITH)
            self.emit(f"{op} {self.freg()}, {self.freg()}, {self.freg()}{self.rounding()}")
        elif kind < 0.40:
            op = self.rng.choice(FP_FUSED)
            self.emit(
                f"{op} {self.freg()}, {self.freg()}, {self.freg()}, {self.freg()}{self.rounding()}"
            )
        elif kind < 0.45:
            self.emit(f"fsqrt.s {self.freg()}, {self.freg()}{self.rounding()}")
        elif kind < 0.55:
            self.emit(f"{self.rng.choice(FP_BITWISE)} {self.freg()}, {self.freg()}, {self.freg()}")
        elif kind < 0.63:
            self.emit(f"{self.rng.choice(FP_COMPARE)} {self.ireg()}, {self.freg()}, {self.freg()}")
        elif kind < 0.71:
            op = self.rng.choice(["fcvt.w.s", "fcvt.wu.s"])
            self.emit(f"{op} {self.ireg()}, {self.freg()}{self.rounding()}")
        elif kind < 0.79:
            op = self.rng.choice(["fcvt.s.w", "fcvt.s.wu"])
            self.emit(f"{op} {self.freg()}, {self.src()}{self.rounding()}")
        elif kind < 0.84:
            self.emit(f"fmv.x.w {self.ireg()}, {self.freg()}")
        elif kind < 0.88:
            self.emit(f"fmv.w.x {self.freg()}, {self.src()}")
        elif kind < 0.91:
            self.emit(f"fclass.s {self.ireg()}, {self.freg()}")
        elif kind < 0.96:
            self.emit(f"flw {self.freg()}, {self.offset(4, self.rng.random() < 0.8)}(gp)")
        else:
            self.emit(f"fsw {self.freg()}, {self.offset(4, self.rng.random() < 0.8)}(gp)")

    def csr_op(self) -> None:
        kind = self.rng.random()
        if kind < 0.30:
            highest = 7 if self.faulty else 4  # 5..7 make the next dyn operation illegal
            self.emit(f"fsrmi {self.rng.randint(0, highest)}")
        elif kind < 0.50:
            self.emit(f"{self.rng.choice(['frflags', 'frrm', 'frcsr'])} {self.ireg()}")
        elif kind < 0.60:
            self.emit(f"fsflagsi {self.rng.randint(0, 31)}")
        elif kind < 0.70:
            self.emit(f"fsflags {self.ireg()}, {self.src()}")
        elif kind < 0.85:
            op = self.rng.choice(["csrrs", "csrrc"])
            self.emit(f"{op} {self.src()}, fflags, {self.src()}")
        elif kind < 0.95:
            op = self.rng.choice(["csrrwi", "csrrsi", "csrrci"])
            self.emit(f"{op} {self.src()}, fflags, {self.rng.randint(0, 31)}")
        else:
            self.emit(f"csrrw {self.ireg()}, fflags, {self.src()}")

    def simple(self) -> None:
        """One instruction that cannot change the flow of control."""
        kind = self.rng.random()
        if kind < 0.45:
            self.integer_op()
        elif kind < 0.65:
            self.memory_op()
        elif kind < 0.93:
            self.fp_op()
        else:
            self.csr_op()

    # ------------------------------------------------------------ control flow

    def skip(self, depth: int) -> None:
        """A forward branch over a few instructions."""
        target = self.label()
        self.emit(f"{self.rng.choice(BRANCHES)} {self.src()}, {self.src()}, {target}")
        self.block(self.rng.randint(1, 4), depth + 1)
        self.lines.append(f"{target}:")

    def loop(self, depth: int) -> None:
        """A counted loop. Its counter is a register nothing else writes."""
        counter = LOOP_COUNTERS[depth]
        top = self.label()
        self.emit(f"addi {counter}, x0, {self.rng.randint(1, 6)}")
        self.lines.append(f"{top}:")
        self.block(self.rng.randint(2, 6), depth + 1)
        self.emit(f"addi {counter}, {counter}, -1")
        self.emit(f"bne {counter}, x0, {top}")

    def call(self) -> None:
        """A call to a new function; one in three calls another function itself."""
        name = f"func{len(self.functions) + 1}"
        self.emit(f"jal ra, {name}")
        body = Generator(self.rng)
        body.faulty = self.faulty
        body.labels = self.labels + 1000 * (len(self.functions) + 1)
        nested = self.rng.random() < 0.33 and len(self.functions) < 6
        self.functions.append([])  # reserve the name before the callee is generated
        slot = len(self.functions) - 1
        if nested:
            body.emit("addi sp, sp, -4")
            body.emit("sw ra, 0(sp)")
        for _ in range(self.rng.randint(1, 5)):
            body.simple()
        if nested:
            body.functions = self.functions
            body.call()
            body.emit("lw ra, 0(sp)")
            body.emit("addi sp, sp, 4")
        body.emit("ret")
        self.functions[slot] = [f"{name}:", *body.lines]

    def indirect_jump(self) -> None:
        """A jalr to a label a little further on."""
        target = self.label()
        self.emit(f"la t6, {target}")
        self.emit("jalr x0, 0(t6)")
        self.simple()  # skipped
        self.lines.append(f"{target}:")

    def print_int(self) -> None:
        self.emit("addi a7, x0, 1")
        self.emit("ecall")

    def block(self, length: int, depth: int) -> None:
        for _ in range(length):
            kind = self.rng.random()
            if kind < 0.08:
                self.skip(depth)
            elif kind < 0.13 and depth < len(LOOP_COUNTERS):
                self.loop(depth)
            elif kind < 0.17 and depth == 0:
                self.call()
            elif kind < 0.19:
                self.indirect_jump()
            elif kind < 0.20:
                self.print_int()
            else:
                self.simple()

    # ------------------------------------------------------------ the whole program

    def program(self, length: int) -> str:
        self.lines += [".text", ".globl main", "main:"]
        self.emit("lui sp, 0x10")  # the stack: grows down from 0x10000
        self.emit("la gp, data")
        for reg in self.rng.sample(INT_REGS, 10):
            value = self.rng.choice([self.rng.choice(INTERESTING_INTS), self.rng.getrandbits(32)])
            self.emit(f"li {reg}, {value}")
        for reg in self.rng.sample(FP_REGS, 16):
            self.emit(f"flw {reg}, {self.offset(4, True)}(gp)")
        self.block(length, 0)
        if self.faulty and self.rng.random() < 0.5:
            self.emit("lw t0, -4(x0)")  # out of bounds
        self.emit("addi a7, x0, 10")
        self.emit("ecall")
        for function in self.functions:
            self.lines += function
        self.lines += [".data", "data:"]
        words = [
            self.rng.choice([self.rng.choice(INTERESTING_FLOATS), self.rng.getrandbits(32)])
            for _ in range(DATA_WORDS)
        ]
        for i in range(0, DATA_WORDS, 8):
            self.lines.append("    .word " + ", ".join(f"0x{w:08x}" for w in words[i : i + 8]))
        return "\n".join(self.lines) + "\n"


def generate(seed: int, index: int) -> str:
    rng = random.Random(seed * 1_000_003 + index)
    return f"# fuzz program: seed {seed}, index {index}\n" + Generator(rng).program(
        rng.randint(20, 120)
    )


def check(path: Path) -> list[str]:
    """Runs one program under every configuration; returns what is wrong."""
    limit = ["--max-cycles", str(MAX_CYCLES)]
    problems = []
    oracle = None
    for name, options in simlib.configurations():
        r = simlib.run(path, options + limit)
        if r.problem:
            problems.append(f"[{name}] {r.problem}")
            continue
        found = simlib.counter_problems(r.dump)
        if name == "single-cycle":
            oracle = r.dump
            if oracle.status == "RUNNING":
                found.append("did not end within the cycle limit")
        elif not name.startswith("none/") and oracle is not None:
            diff = difference(r.dump, oracle)
            if diff:
                found.append(diff)
            executed = oracle.counters["cycles"]
            if oracle.status == "ECALL_EXIT" and r.dump.counters["retired"] != executed:
                found.append(
                    f"retired = {r.dump.counters['retired']}, single-cycle executed {executed}"
                )
        problems += [f"[{name}] {p}" for p in found]
    return problems


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--start", type=int, default=0, help="index of the first program")
    ap.add_argument("--count", type=int, default=200)
    ap.add_argument("--emit", action="store_true", help="print the programs instead of running")
    a = ap.parse_args()

    indices = range(a.start, a.start + a.count)
    if a.emit:
        for i in indices:
            print(generate(a.seed, i), end="")
        return 0
    if not simlib.RVSIM.exists():
        print("error: ./rvsim not found: run make first")
        return 2

    with tempfile.TemporaryDirectory(prefix="rvfuzz-") as tmp:

        def one(index: int) -> tuple[int, list[str]]:
            path = Path(tmp) / f"fuzz_{a.seed}_{index}.s"
            path.write_text(generate(a.seed, index))
            return index, check(path)

        with ThreadPoolExecutor() as pool:
            results = list(pool.map(one, indices))

    failed = 0
    for index, problems in results:
        if not problems:
            continue
        failed += 1
        FAILURES.mkdir(exist_ok=True)
        saved = FAILURES / f"fuzz_{a.seed}_{index}.s"
        saved.write_text(generate(a.seed, index))
        print(f"FAIL seed {a.seed} index {index} (saved as {saved.relative_to(ROOT)})")
        for p in problems[:6]:
            print(f"       {p}")
    print(
        f"{a.count - failed}/{a.count} random programs agree in all"
        f" {len(simlib.configurations())} configurations (seed {a.seed})"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
