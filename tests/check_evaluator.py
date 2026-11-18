#!/usr/bin/env python3
"""The course's automated evaluation, run on this repository.

tests/evaluator/ is the student package as handed out: evaluate.py (the
script the final evaluation uses), ref_ui/ (the reference ui/ it puts in
place of ours before building) and a sample test. This check

  * requires ui/ to be byte for byte the reference ui/, so that our own
    build is the evaluator's build;
  * builds the repository exactly as evaluate.py does (its own
    prepare_and_build(): a clean copy, ref_ui/ swapped in, plain make);
  * runs every test it can grade -- the sample, and every run of the
    course's sample tests in tests/reference/ (labs 2 and 3 with --lab N) --
    the way evaluate.py runs one (./rvsim prog.s --batch <RUN options>,
    stdin closed, 10 s limit) and grades it with evaluate.py's own
    parse_dump(): all 32 registers (x1-x31, pc), every counter and the
    final status must match;
  * runs evaluate.py itself, end to end, on the sample.

Usage: python3 tests/check_evaluator.py [-v]
"""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from run_tests import ROOT

EVALUATOR = ROOT / "tests" / "evaluator"
REFERENCE = ROOT / "tests" / "reference"
sys.path.insert(0, str(EVALUATOR))
try:
    import evaluate  # the course's script, imported for its parser
except ImportError:  # not in the submission zip
    evaluate = None

LAB_OF = {"lab2_pipeline": 2, "lab3_hazards": 3, "lab4_branch": 4, "lab5_fp": 5}


def cases() -> list[tuple[str, Path, list[str], Path]]:
    """(name, program, options, expected output) for every gradable run."""
    sample = EVALUATOR / "sample.s"
    found = [("sample", sample, evaluate.run_options(str(sample)), EVALUATOR / "sample.txt")]
    for program in sorted(REFERENCE.glob("lab*/*.s")):
        lab = LAB_OF.get(program.parent.name)
        if lab is None:
            continue
        for line in program.read_text().splitlines():
            if not line.startswith("# RUN: "):
                continue
            name, *options = line[len("# RUN: ") :].split()
            golden = program.parent / "expected" / f"{program.stem}.{name}.out"
            if not golden.exists():
                continue
            if lab in (2, 3):
                options += ["--lab", str(lab)]
            label = f"{program.parent.name}/{program.stem} [{name}]"
            found.append((label, program, options, golden))
    return found


def grade(exe: str, work: Path, program: Path, options: list[str], expected: Path) -> str | None:
    """None if the run gets full marks, else what is wrong."""
    want_regs, want_status, want_cnt = evaluate.parse_dump(expected.read_text())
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
    got_regs, got_status, got_cnt = evaluate.parse_dump(p.stdout.decode(errors="replace"))
    keys = [*range(1, 32), "pc"]
    bad = [f"x{k}" if k != "pc" else "pc" for k in keys if got_regs.get(k) != want_regs[k]]
    bad += [c for c in evaluate.COUNTERS if c in want_cnt and got_cnt.get(c) != want_cnt[c]]
    if got_status != want_status:
        bad.append(f"status {got_status}")
    return ", ".join(bad) or None


def main() -> int:
    verbose = "-v" in sys.argv
    if not (EVALUATOR / "evaluate.py").exists():  # e.g. in the submission zip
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
        for name, program, options, expected in all_cases:
            problem = grade(exe, work, program, options, expected)
            if problem:
                failed.append(f"{name}: {problem}")
            elif verbose:
                print(f"ok   {name}")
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
    if "register state match= 100% ,counter match = 100%" not in proc.stdout:
        problems.append(f"evaluate.py on the sample: {proc.stdout.strip() or proc.stderr.strip()}")

    for line in failed + problems:
        print(f"FAIL {line}")
    print(
        f"{len(all_cases) - len(failed)}/{len(all_cases)} runs got full marks from the"
        " course's evaluator"
    )
    return 1 if failed or problems else 0


if __name__ == "__main__":
    sys.exit(main())
