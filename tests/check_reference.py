#!/usr/bin/env python3
"""The course's sample tests (tests/reference/, as handed out).

Fifteen programs, three per lab. Each "# RUN: <name> <options>" line of a
program names one run, and expected/<program>.<name>.out is what the
course's reference simulator printed for it. The folder's README.md gives
what every program prints, and the course's "Cycles references" table the
single-cycle and pipeline cycle counts. Every golden is compared in full:
every register (x, and f + fcsr where the golden has them), pc, the
status, what the program printed and every counter.

The goldens of labs 4 and 5, and every single-cycle golden, were made by
the final design, and ./rvsim must reproduce them as they are.

The pipeline goldens of labs 2 and 3 were made by the earlier designs of
those labs, which differ from the final one in two ways only: there was no
branch prediction (every branch was fetched as not taken) and jal was
resolved in EX like a branch, at the usual 2-cycle cost, instead of in IF.
(Lab 2 had no hazard unit either, which is --hazard none.) To check those
runs, this script builds the simulator a second time in a temporary
folder with that one difference, jal not redirected in IF, and runs it
with --predictor not-taken. That covers the deliberately wrong results of
the runs without a hazard unit too, which test stale register values,
faults and the counters around them.

Usage: python3 tests/check_reference.py [-v]
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import simlib
from simlib import FP_ABI, INT_ABI, ROOT, Dump

REFERENCE = ROOT / "tests" / "reference"
EARLIER_DESIGN = ("lab2_pipeline", "lab3_hazards")

# From tests/reference/README.md: what each program prints when it runs correctly.
PRINTS = {
    "s1_alu": "2016", "s2_memory": "36", "s3_control": "755120",
    "p1_broad": "", "p2_edge": "", "p3_kernel": "1939",
    "h1_broad": "59", "h2_edge": "28", "h3_kernel": "1939",
    "b1_patterns": "703233", "b2_adversarial": "4078", "b3_applied": "697645586",
    "f1_broad": "11", "f2_special": "12", "f3_kernel": "1432536311",
}  # fmt: skip

# From the course's "Cycles references" table: cycles of the single-cycle
# model, and of the pipeline with its default options (labs 4 and 5).
SINGLE_CYCLE = {
    "s1_alu": 41, "s2_memory": 87, "s3_control": 634,
    "p1_broad": 91, "p2_edge": 43, "p3_kernel": 658,
    "h1_broad": 43, "h2_edge": 30, "h3_kernel": 321,
    "b1_patterns": 1330, "b2_adversarial": 4739, "b3_applied": 3195,
    "f1_broad": 42, "f2_special": 66, "f3_kernel": 197,
}  # fmt: skip
PIPELINE = {
    "b1_patterns": 1476, "b2_adversarial": 4985, "b3_applied": 3982,
    "f1_broad": 46, "f2_special": 71, "f3_kernel": 222,
}  # fmt: skip

# The one line that makes IF redirect a jal (pipeline/pipeline.c, predict_next).
JAL_IN_IF = "    if (opcode == OPC_JAL) return pc + (uint32_t)imm_j(raw);\n"
SOURCES = ("core", "assembler", "isa", "pipeline", "ui", "main.c", "Makefile")

_RUN_LINE = re.compile(r"^#[ \t]*RUN:[ \t]*(\S+)[ \t]*([^\n]*)$", re.M)
_GOLDEN_FP = re.compile(r"^-+ fp registers -+$", re.M)


def build_earlier_design(work: Path) -> tuple[Path | None, str]:
    """Builds the simulator with jal resolved in EX: (rvsim, "") or (None, why not)."""
    for name in SOURCES:
        source = ROOT / name
        if source.is_dir():
            shutil.copytree(source, work / name, ignore=shutil.ignore_patterns("*.o", "*.d"))
        else:
            shutil.copy(source, work / name)
    pipeline = work / "pipeline" / "pipeline.c"
    text = pipeline.read_text()
    if text.count(JAL_IN_IF) != 1:
        return None, "predict_next() in pipeline/pipeline.c no longer has the expected jal line"
    pipeline.write_text(text.replace(JAL_IN_IF, ""))
    p = subprocess.run(["make", "-s"], cwd=work, capture_output=True, text=True)
    if p.returncode != 0:
        return None, "make failed: " + (p.stderr.strip() or p.stdout.strip())[-300:]
    return work / "rvsim", ""


def parse_golden(text: str) -> tuple[Dump | None, bool]:
    """A golden's state, and whether it has f registers. The older goldens
    stop at the x registers, so the missing block is filled in for the
    parser and then ignored."""
    has_fp = bool(_GOLDEN_FP.search(text))
    if not has_fp:
        blank = "".join(f"f{i} /x =0x00000000  " for i in range(32)) + "\nfcsr =0x00000000\n"
        text = text.replace("\npc = ", "\n" + blank + "pc = ", 1)
    return simlib.parse_dump(text), has_fp


def compare(got: Dump, want: Dump, has_fp: bool) -> list[str]:
    """What differs from a golden."""
    bad = [
        f"{INT_ABI[i]} = 0x{got.regs[i]:08x} (golden 0x{want.regs[i]:08x})"
        for i in range(32)
        if got.regs[i] != want.regs[i]
    ]
    if has_fp:
        bad += [
            f"{FP_ABI[i]} = 0x{got.fregs[i]:08x} (golden 0x{want.fregs[i]:08x})"
            for i in range(32)
            if got.fregs[i] != want.fregs[i]
        ]
        if got.fcsr != want.fcsr:
            bad.append(f"fcsr = 0x{got.fcsr:08x} (golden 0x{want.fcsr:08x})")
    if got.pc != want.pc:
        bad.append(f"pc = 0x{got.pc:08x} (golden 0x{want.pc:08x})")
    if got.status != want.status:
        bad.append(f"status {got.status} (golden {want.status})")
    if got.detail != want.detail:
        bad.append(f"message {got.detail!r} (golden {want.detail!r})")
    if got.output != want.output:
        bad.append(f"printed {got.output!r} (golden {want.output!r})")
    for name, value in want.counters.items():
        if got.counters.get(name) != value:
            bad.append(f"{name} = {got.counters.get(name)} (golden {value})")
    return bad


def check_run(program: Path, name: str, options: list[str], earlier: Path | None) -> list[str]:
    """What is wrong with one "# RUN:" line (or the default run)."""
    stem = program.stem
    single = "--single-cycle" in options
    exe: Path = simlib.RVSIM
    if program.parent.name in EARLIER_DESIGN and not single:
        if earlier is None:
            return ["the earlier design could not be built"]
        exe, options = earlier, [*options, "--predictor", "not-taken"]
        if "--hazard" not in options:
            options += ["--hazard", "none"]  # lab 2's pipeline had no hazard unit

    r = simlib.run(program, options, exe=exe)
    if r.problem:
        return [r.problem]
    got, bad = r.dump, []

    golden = program.parent / "expected" / f"{stem}.{name}.out"
    if golden.exists():
        want, has_fp = parse_golden(golden.read_text())
        if want is None:
            return [f"cannot read {golden.name}"]
        bad += compare(got, want, has_fp)

    if "none" not in options and got.output != PRINTS[stem]:
        bad.append(f"printed {got.output!r}, the course's README says {PRINTS[stem]!r}")
    table = SINGLE_CYCLE if single else PIPELINE if not options else {}
    if stem in table and got.counters["cycles"] != table[stem]:
        bad.append(f"cycles = {got.counters['cycles']}, the course's table says {table[stem]}")
    return bad


def main() -> int:
    verbose = "-v" in sys.argv[1:]
    if not simlib.RVSIM.exists():
        print("error: ./rvsim not found: run make first")
        return 2

    total = failed = 0
    with tempfile.TemporaryDirectory(prefix="rvref-") as tmp:
        earlier, why = build_earlier_design(Path(tmp))
        if earlier is None:
            print(f"FAIL cannot build the earlier design: {why}")
        for program in sorted(REFERENCE.glob("lab*/*.s")):
            runs = [(n, o.split()) for n, o in _RUN_LINE.findall(program.read_text())]
            if program.parent.name not in EARLIER_DESIGN:
                runs.append(("defaults", []))  # the course's table: pipeline cycles
            if program.parent.name == "lab1_skeleton":
                runs = [("single-cycle", ["--single-cycle"])]  # lab 1 has no RUN lines
            for name, options in runs:
                label = f"{program.parent.name}/{program.stem} [{name}]"
                bad = check_run(program, name, options, earlier)
                total += 1
                if bad:
                    failed += 1
                    print(f"FAIL {label}")
                    for b in bad[:8]:
                        print(f"       {b}")
                    if len(bad) > 8:
                        print(f"       ... and {len(bad) - 8} more")
                elif verbose:
                    print(f"ok   {label}")
    print(f"{total - failed}/{total} reference runs match the course's sample tests")
    return 1 if failed or earlier is None else 0


if __name__ == "__main__":
    sys.exit(main())
