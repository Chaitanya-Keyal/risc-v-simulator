#!/usr/bin/env python3
"""The course's sample tests, run against the reference implementation's goldens.

tests/reference/ is the sample test suite as handed out: three programs per
lab, the command lines each one runs ("# RUN: name options") and, for labs 2
to 5, the reference implementation's complete output for each run in
expected/<program>.<name>.out. Every run must print exactly that, byte for
byte. Programs run from a scratch directory as tests/<program>.s, the path
the goldens were made with.

The lab 1 (skeleton) programs have no goldens: the handout runs them with
plain --batch on the single-cycle model. Their cycle counts and output are
the ones the course published ("Cycles references", the oracle column), and
plain --batch must give exactly the --single-cycle output for them, since
they are not written for a pipeline without hazard handling.

Every run is also repeated with --lab N for its lab, which must not change
anything.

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
        for args in ([], ["--lab", "1"]):
            runs += 1
            got = rvsim(workdir, program.name, args)
            if got != ref:
                shown = " ".join(args) or "plain --batch"
                problems.append(f"{program.stem} {shown}: differs from --single-cycle")
                if verbose:
                    problems.append(difference(ref, got))
        return runs, problems
    for name, options in RUN.findall(program.read_text()):
        golden = program.parent / "expected" / f"{program.stem}.{name}.out"
        if not golden.exists():
            continue
        want = golden.read_text()
        variants = [options.split()]
        if lab:
            variants.append([*options.split(), "--lab", str(lab)])
        for args in variants:
            runs += 1
            got = rvsim(workdir, program.name, args)
            if got != want:
                problems.append(f"{program.parent.name}/{program.stem} [{' '.join(args) or name}]")
                if verbose:
                    problems.append(difference(want, got))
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
