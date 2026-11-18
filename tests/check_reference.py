#!/usr/bin/env python3
"""The course's sample tests, run against the reference implementation's goldens.

tests/reference/ is the sample test suite as handed out: three programs per
lab, the command lines each one runs ("# RUN: name options") and, for labs 2
to 5, the reference implementation's complete output for each run in
expected/<program>.<name>.out. Every run must print exactly that, byte for
byte. Programs run from a scratch directory as tests/<program>.s, the path
the goldens were made with.

Each lab's reference was its own program, and labs 2 and 3 gave the same
options other meanings (no hazard handling, no predictor), so their runs
add --lab 2 or --lab 3. Labs 4 and 5 are the finished simulator: their runs
must match as given, and with --lab 4/5 too. The lab 5 goldens come from an
older ui/ that printed the f registers before pc; the reference ui/ the
evaluator uses prints none, so they are compared without that block, and
the block itself against --fregs, which prints it after the dump.

The lab 1 (skeleton) programs have no goldens: the handout ran them on the
single-cycle model. Their cycle counts and output are the ones the course
published ("Cycles references", the oracle column), and --lab 1 must give
exactly the --single-cycle output.

--dir DIR checks the programs in DIR the same way, with their goldens in
DIR/expected/: the course's install recipe copies a lab's sample programs
into tests/ and its goldens into tests/expected/, and `make test` then
runs this on tests/.

Usage: python3 tests/check_reference.py [-v] [--dir DIR] [SUBSTRING ...]
"""

from __future__ import annotations

import difflib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from run_tests import ROOT, RVSIM

REFERENCE = ROOT / "tests" / "reference"
LAB_OF = {"lab1_skeleton": 1, "lab2_pipeline": 2, "lab3_hazards": 3, "lab4_branch": 4, "lab5_fp": 5}
# lab 1: (oracle cycles, printed output), from the course's cycle references
SKELETON = {"s1_alu": (41, "2016"), "s2_memory": (87, "36"), "s3_control": (634, "755120")}
RUN = re.compile(r"^# RUN: (\S+)[ \t]*([^\n]*)$", re.M)
CYCLES = re.compile(r"^status = ECALL_EXIT   cycles = (\d+)$", re.M)


def rvsim(workdir: Path, name: str, args: list[str]) -> str:
    proc = subprocess.run(
        [str(RVSIM), f"tests/{name}", "--batch", *args],
        cwd=workdir,
        capture_output=True,
        text=True,
        stdin=subprocess.DEVNULL,
        timeout=120,
    )
    return proc.stdout


def difference(want: str, got: str) -> str:
    diff = difflib.unified_diff(want.splitlines(), got.splitlines(), "golden", "rvsim", n=0)
    return "\n".join(f"       {line}" for line in list(diff)[2:12])


FP_HEADER = "------------------------- fp registers ----------------------------"


def split_fp_block(text: str) -> tuple[str, list[str]]:
    """The output without its f-register block (header to fcsr line), and that block."""
    lines = text.splitlines(keepends=True)
    if FP_HEADER + "\n" not in lines:
        return text, []
    start = lines.index(FP_HEADER + "\n")
    end = next(i for i in range(start, len(lines)) if lines[i].startswith("fcsr ="))
    return "".join(lines[:start] + lines[end + 1 :]), [
        ln.rstrip("\n") for ln in lines[start : end + 1]
    ]


def check_program(workdir: Path, program: Path, verbose: bool) -> tuple[int, list[str]]:
    shutil.copy(program, workdir / "tests" / program.name)
    lab = LAB_OF.get(program.parent.name)  # None for a --dir program
    runs, problems = 0, []
    if lab == 1:
        cycles, printed = SKELETON[program.stem]
        ref = rvsim(workdir, program.name, ["--single-cycle"])
        m = CYCLES.search(ref)
        if not m or int(m.group(1)) != cycles or ref.splitlines()[1] != printed:
            problems.append(f"{program.stem} --single-cycle: want {cycles} cycles, '{printed}'")
        runs += 1
        got = rvsim(workdir, program.name, ["--lab", "1"])
        if got != ref:
            problems.append(f"{program.stem} --lab 1: differs from --single-cycle")
            if verbose:
                problems.append(difference(ref, got))
        return runs, problems
    for name, options in RUN.findall(program.read_text()):
        golden = program.parent / "expected" / f"{program.stem}.{name}.out"
        if not golden.exists():
            continue
        want, want_fp = split_fp_block(golden.read_text())
        if lab in (2, 3):
            variants = [[*options.split(), "--lab", str(lab)]]
        elif lab:
            variants = [options.split(), [*options.split(), "--lab", str(lab)]]
        else:
            variants = [options.split()]
        for args in variants:
            runs += 1
            got = rvsim(workdir, program.name, args)
            shown = f"{program.parent.name}/{program.stem} [{' '.join(args) or name}]"
            if got != want:
                problems.append(shown)
                if verbose:
                    problems.append(difference(want, got))
            elif want_fp:
                with_fp = rvsim(workdir, program.name, [*args, "--fregs"]).splitlines()
                start = with_fp.index(FP_HEADER) if FP_HEADER in with_fp else len(with_fp)
                if with_fp[start : start + len(want_fp)] != want_fp:
                    problems.append(f"{shown} --fregs: f registers differ")
    return runs, problems


def main() -> int:
    args = sys.argv[1:]
    verbose = "-v" in args
    directory = None
    if "--dir" in args:
        i = args.index("--dir")
        directory = Path(args[i + 1])
        del args[i : i + 2]
    only = [a for a in args if not a.startswith("-")]
    if not RVSIM.exists():
        print(f"{RVSIM} not found: run make first", file=sys.stderr)
        return 2
    if directory:  # programs with # RUN: lines and goldens in DIR/expected
        programs = [p for p in sorted(directory.glob("*.s")) if RUN.search(p.read_text())]
    else:
        programs = sorted(REFERENCE.glob("lab*/*.s"))
    programs = [p for p in programs if not only or any(o in str(p) for o in only)]
    if directory and not programs:
        print(f"no programs with # RUN: lines in {directory} (copy a lab's samples there)")
        return 0
    runs, failed = 0, 0
    with tempfile.TemporaryDirectory(prefix="rvref-") as tmp:
        workdir = Path(tmp)
        (workdir / "tests").mkdir()
        for program in programs:
            n, problems = check_program(workdir, program, verbose)
            runs += n
            failed += sum(1 for p in problems if not p.startswith(" "))
            for line in problems:
                print(line if line.startswith(" ") else f"FAIL {line}")
    where = f"golden runs in {directory}" if directory else "reference runs"
    print(f"{runs - failed}/{runs} {where} matched the course's goldens")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
