#!/usr/bin/env python3
"""The course's automated evaluation, run on this repository.

tests/evaluator/ is the course's self-check package as handed out:
evaluate.py (the script the final evaluation uses), ref_ui/ (the ui/ it
puts in place of ours before building) and a sample test. This check

  * requires ui/ to be byte for byte the reference ui/, so that our own
    build is the evaluator's build;
  * builds the repository exactly as evaluate.py does (its own
    prepare_and_build(): a clean copy, ref_ui/ swapped in, plain make);
  * runs every test it can grade, the way evaluate.py runs one (./rvsim
    prog.s --batch <RUN options>, no input, 10 s limit), and grades it with
    evaluate.py's own parser and register lists: the sample, and every run
    of the course's lab 4 and lab 5 sample tests (tests/reference/). Every
    graded register, every graded counter and the status must match;
  * runs evaluate.py itself, end to end, on the sample.

Usage: python3 tests/check_evaluator.py [-v]
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from simlib import ROOT

EVALUATOR = ROOT / "tests" / "evaluator"
REFERENCE = ROOT / "tests" / "reference"
FULL_MARKS = "register state match= 100% ,counter match = 100%"

sys.path.insert(0, str(EVALUATOR))
try:
    import evaluate  # the course's script
except ImportError:  # the package is not part of the submission zip
    evaluate = None

_RUN_LINE = re.compile(r"^#[ \t]*RUN:[ \t]*(\S+)[ \t]*([^\n]*)$", re.M)


def cases() -> list[tuple[str, Path, list[str], Path, list]]:
    """(name, program, options, expected output, graded registers) of
    every run that can be graded."""
    sample = EVALUATOR / "sample.s"
    keys, _ = evaluate.grade_keys(str(sample))
    found = [("sample", sample, evaluate.run_options(str(sample)), EVALUATOR / "sample.txt", keys)]
    for lab, keys in (
        ("lab4_branch", evaluate.INT_KEYS),
        ("lab5_fp", evaluate.INT_KEYS + evaluate.FP_KEYS),
    ):
        for program in sorted((REFERENCE / lab).glob("*.s")):
            for name, options in _RUN_LINE.findall(program.read_text()):
                golden = program.parent / "expected" / f"{program.stem}.{name}.out"
                if golden.exists():
                    label = f"{lab}/{program.stem} [{name}]"
                    found.append((label, program, options.split(), golden, keys))
    return found


def grade(exe: str, work: Path, program: Path, options: list[str], expected: Path, keys: list):
    """None if the run gets full marks, else what is wrong."""
    want_regs, want_status, want_counters = evaluate.parse_dump(expected.read_text())
    prog = work / "prog.s"
    shutil.copy(program, prog)
    try:
        p = subprocess.run(
            [exe, str(prog), "--batch", *options],
            cwd=work,
            stdin=subprocess.DEVNULL,
            capture_output=True,
            timeout=evaluate.RUN_TIMEOUT_S,
        )
    except subprocess.TimeoutExpired:
        return f"did not finish within {evaluate.RUN_TIMEOUT_S} s"
    if p.returncode != 0:
        return f"exit code {p.returncode}"
    got_regs, got_status, got_counters = evaluate.parse_dump(p.stdout.decode(errors="replace"))
    bad = [evaluate.reg_name(k) for k in keys if got_regs.get(k) != want_regs[k]]
    bad += [
        c
        for c in evaluate.COUNTERS
        if c in want_counters and got_counters.get(c) != want_counters[c]
    ]
    if got_status != want_status:
        bad.append(f"status {got_status}")
    return ", ".join(bad) or None


def main() -> int:
    verbose = "-v" in sys.argv[1:]
    if evaluate is None:
        print("skipped: the course's evaluator package is not in tests/evaluator/")
        return 0

    problems = []  # not about one run
    for name in ("cli_display.c", "cli_display.h"):
        if (ROOT / "ui" / name).read_bytes() != (EVALUATOR / "ref_ui" / name).read_bytes():
            problems.append(f"ui/{name} is not the reference ui/'s")

    failed = []
    all_cases = cases()
    work = Path(tempfile.mkdtemp(prefix="rveval-"))
    try:
        exe, err = evaluate.prepare_and_build(str(ROOT), str(work))
        if exe is None:
            print(f"FAIL cannot build the way evaluate.py does: {err}")
            return 1
        for name, program, options, expected, keys in all_cases:
            problem = grade(exe, work, program, options, expected, keys)
            if problem:
                failed.append(f"{name}: {problem}")
            elif verbose:
                print(f"ok   {name}: {len(keys)} registers")
    finally:
        shutil.rmtree(work, ignore_errors=True)

    # evaluate.py itself, end to end, on the sample
    proc = subprocess.run(
        [sys.executable, str(EVALUATOR / "evaluate.py"), str(ROOT), "sample.s", "sample.txt"],
        cwd=EVALUATOR,
        capture_output=True,
        text=True,
        timeout=600,
    )
    if FULL_MARKS not in proc.stdout:
        problems.append(f"evaluate.py on the sample: {proc.stdout.strip() or proc.stderr.strip()}")

    for line in failed + problems:
        print(f"FAIL {line}")
    print(
        f"{len(all_cases) - len(failed)}/{len(all_cases)} runs get full marks from the"
        " course's evaluator"
    )
    return 1 if failed or problems else 0


if __name__ == "__main__":
    sys.exit(main())
