#!/usr/bin/env python3
"""The test programs' expected values, checked in RARS 1.6.

The expectations written in a program's comments (tests/annotations.py)
were worked out by hand. This script runs each program in RARS, the
simulator used in the course's labs, and checks that its @expect,
@expect-freg, @expect-fflags and @expect-output hold there as well: an
independent check of the expectations themselves, not of ./rvsim.

RARS lays memory out differently (code at 0x00400000, data at
0x10010000), so the expectations never name a register whose value is an
address. A program that RARS cannot run the same way (a fault, an address
of this simulator's layout, one of RARS's deviations from the F
specification) says so with "# @rars no" and a comment giving the reason;
it is skipped.

Usage: python3 tests/check_rars.py [-j N] [program.s or directory ...]
Set RARS_JAR to use another jar (default ~/opt/rars/rars1_6.jar). Without
Java or the jar the script says so and passes.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from annotations import Expectations, collect_programs, parse_annotations
from run_tests import display_name
from simlib import FP_ABI, INT_ABI

DEFAULT_JAR = Path.home() / "opt" / "rars" / "rars1_6.jar"
STEP_LIMIT = 5_000_000
ASSEMBLY_ERROR = 2  # the exit code RARS is asked to use for one (option ae2)
_REGISTER = re.compile(r"(\S+)\t0x([0-9a-fA-F]{8})")


def rars_status(stderr: str, returncode: int) -> str:
    """RARS's way of ending, in this simulator's status names."""
    if returncode == ASSEMBLY_ERROR or "Processing terminated due to errors" in stderr:
        return "ASSEMBLY_ERROR"
    if "Runtime exception" in stderr:
        return "RUNTIME_ERROR"
    if "Program terminated by calling exit" in stderr:
        return "ECALL_EXIT"
    if "maximum step limit" in stderr:
        return "RUNNING"
    return "UNKNOWN"


def check_program(jar: Path, path: Path) -> tuple[str, list[str]]:
    """(PASS, FAIL or SKIP, details) for one program."""
    try:
        exp = parse_annotations(path)
    except ValueError as e:
        return "FAIL", [str(e)]
    if not exp.rars:
        return "SKIP", []
    if exp.status != "ECALL_EXIT":
        return "FAIL", [f"ends in {exp.status}, which RARS cannot report: mark it @rars no"]

    names = [INT_ABI[i] for i in sorted(exp.regs)] + [FP_ABI[i] for i in sorted(exp.fregs)]
    if exp.fflags is not None:
        names.append("fflags")
    cmd = ["java", "-Djava.awt.headless=true", "-jar", str(jar)]
    cmd += ["nc", "me", "sm", "ae2", str(STEP_LIMIT), *names, str(path)]
    try:
        proc = subprocess.run(
            cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=120
        )
    except subprocess.TimeoutExpired:
        return "FAIL", ["RARS did not finish within 120 s"]
    values = {}
    for line in proc.stderr.splitlines():
        m = _REGISTER.fullmatch(line.strip())
        if m:
            values[m.group(1)] = int(m.group(2), 16)
    return verdict(exp, values, proc.stdout, rars_status(proc.stderr, proc.returncode), proc.stderr)


def verdict(
    exp: Expectations, values: dict[str, int], stdout: str, status: str, stderr: str
) -> tuple[str, list[str]]:
    problems = []
    if status != "ECALL_EXIT":
        first_error = next((ln for ln in stderr.splitlines() if "rror" in ln), "")
        problems.append(f"RARS ended in {status} {first_error}".rstrip())

    def compare(name: str, want: int, mask: int = 0xFFFFFFFF) -> None:
        got = values.get(name)
        if got is None or got & mask != want:
            shown = "nothing" if got is None else f"0x{got & mask:08x}"
            problems.append(f"{name}: expected 0x{want:08x}, RARS has {shown}")

    for reg, want in sorted(exp.regs.items()):
        compare(INT_ABI[reg], want)
    for reg, want in sorted(exp.fregs.items()):
        compare(FP_ABI[reg], want)
    if exp.fflags is not None:
        compare("fflags", exp.fflags, 0x1F)
    if exp.output is not None and stdout != exp.output:
        problems.append(f"printed {stdout!r}, expected {exp.output!r}")
    return ("FAIL", problems) if problems else ("PASS", [])


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("targets", nargs="*", help="programs or directories (default: tests/programs)")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("-v", "--verbose", action="store_true", help="name every program")
    a = ap.parse_args()

    jar = Path(os.environ.get("RARS_JAR", DEFAULT_JAR)).expanduser()
    if shutil.which("java") is None or not jar.is_file():
        print(f"skipped: needs Java and the RARS jar ({jar}; set RARS_JAR)")
        return 0
    programs = collect_programs(a.targets)
    with ThreadPoolExecutor(max_workers=max(1, a.jobs)) as pool:
        results = list(pool.map(lambda p: check_program(jar, p), programs))

    counts = {"PASS": 0, "FAIL": 0, "SKIP": 0}
    for path, (result, details) in zip(programs, results, strict=True):
        counts[result] += 1
        if result == "FAIL" or a.verbose:
            print(f"{result:<4} {display_name(path)}")
            for d in details:
                print(f"       {d}")
    print(
        f"{counts['PASS']} programs hold in RARS, {counts['FAIL']} do not,"
        f" {counts['SKIP']} cannot run there (@rars no)"
    )
    return 1 if counts["FAIL"] else 0


if __name__ == "__main__":
    sys.exit(main())
