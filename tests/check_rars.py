#!/usr/bin/env python3
"""Check the @expect annotations of the test programs against RARS.

The annotation format is described in tests/annotations.py.

Programs marked "@rars yes" (the default) must assemble and run identically in
RARS, the reference simulator used in the labs, so their annotations can be
verified independently of our simulator:

    python3 tests/check_rars.py                    # every program
    python3 tests/check_rars.py tests/programs/fp  # one category

RARS lays memory out differently (text at 0x00400000, data at 0x10010000), so
annotations only ever name registers whose values do not depend on addresses,
and memory checks (@expect-mem) are not verified here.

A program's --max-cycles N (from @args) becomes the RARS step limit (rvsim
counts clock cycles and RARS instructions, which are the same thing only in
the single-cycle model, so a test's limit should let the program finish).

Set RARS_JAR to use a different jar (default ~/opt/rars/rars1_6.jar).
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from annotations import FP_ABI, INT_ABI, TESTS_DIR, collect_programs, parse_annotations

DEFAULT_JAR = Path.home() / "opt" / "rars" / "rars1_6.jar"
STEP_LIMIT = 5_000_000
RARS_ASSEMBLY_ERROR = 2  # exit code requested with the ae2 option

# ---------------------------------------------------------------------------
# Running RARS
# ---------------------------------------------------------------------------


def rars_status(stderr: str, returncode: int) -> str:
    """Map RARS's termination message onto our status names."""
    if returncode == RARS_ASSEMBLY_ERROR or "Processing terminated due to errors" in stderr:
        return "ASSEMBLY_ERROR"
    if "Runtime exception" in stderr:
        return "RUNTIME_ERROR"
    if "Program terminated by calling exit" in stderr:
        return "ECALL_EXIT"
    if "maximum step limit" in stderr:
        return "RUNNING"  # what rvsim reports when --max-cycles stops it
    if "dropping off the bottom" in stderr:
        return "DROPPED_OFF_BOTTOM"
    return "UNKNOWN"


def step_limit(args: list[str]) -> int:
    """The program's --max-cycles if its @args set one, else STEP_LIMIT."""
    limit = STEP_LIMIT
    for i, arg in enumerate(args):
        if arg == "--max-cycles" and i + 1 < len(args):
            limit = int(args[i + 1], 0)
        elif arg.startswith("--max-cycles="):
            limit = int(arg.partition("=")[2], 0)
    return limit


def run_rars(jar: Path, path: Path, ann: dict) -> dict:
    """Run one program in RARS (fed its @stdin), returning its registers, output and status."""
    names = [INT_ABI[i] for i in sorted(ann["regs"])]
    names += [FP_ABI[i] for i in sorted(ann["fregs"])]
    if ann["fflags"] is not None:
        names.append("fflags")
    limit = step_limit(ann["args"])
    cmd = ["java", "-Djava.awt.headless=true", "-jar", str(jar)]
    cmd += ["nc", "me", "sm", "ae2", "se3", str(limit), *names, str(path)]
    feed = {"stdin": subprocess.DEVNULL} if ann["stdin"] is None else {"input": ann["stdin"]}
    proc = subprocess.run(cmd, check=False, capture_output=True, text=True, timeout=120, **feed)
    values = {}
    for line in proc.stderr.splitlines():
        m = re.fullmatch(r"(\S+)\t0x([0-9a-fA-F]{8})", line.strip())
        if m:
            values[m.group(1)] = int(m.group(2), 16)
    return {
        "values": values,
        "stdout": proc.stdout,
        "stderr": proc.stderr,
        "status": rars_status(proc.stderr, proc.returncode),
    }


def check_program(jar: Path, path: Path) -> tuple:
    """Returns (verdict, details) with verdict PASS, FAIL or SKIP."""
    try:
        ann = parse_annotations(path)
    except (OSError, ValueError) as e:
        return "FAIL", [str(e)]
    if not ann["rars"]:
        return "SKIP", ["@rars no"]
    try:
        res = run_rars(jar, path, ann)
    except subprocess.TimeoutExpired:
        return "FAIL", ["RARS timed out"]

    problems = []
    if res["status"] != ann["status"]:
        first_error = next((ln for ln in res["stderr"].splitlines() if "Error" in ln), "")
        problems.append(f"status: expected {ann['status']}, RARS {res['status']} {first_error}")
    for idx, want in sorted(ann["regs"].items()):
        got = res["values"].get(INT_ABI[idx])
        if got != want:
            got_s = "missing" if got is None else f"0x{got:08x}"
            problems.append(f"{INT_ABI[idx]}: expected 0x{want:08x}, RARS {got_s}")
    for idx, want in sorted(ann["fregs"].items()):
        got = res["values"].get(FP_ABI[idx])
        if got != want:
            got_s = "missing" if got is None else f"0x{got:08x}"
            problems.append(f"{FP_ABI[idx]}: expected 0x{want:08x}, RARS {got_s}")
    if ann["fflags"] is not None:
        got = res["values"].get("fflags")
        if got is None or (got & 0x1F) != ann["fflags"]:
            got_s = "missing" if got is None else f"0x{got & 0x1F:02x}"
            problems.append(f"fflags: expected 0x{ann['fflags']:02x}, RARS {got_s}")
    if ann["output"] is not None and res["stdout"] != ann["output"]:
        problems.append(f"output: expected {ann['output']!r}, RARS {res['stdout']!r}")
    return ("FAIL", problems) if problems else ("PASS", [])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("targets", nargs="*", help="programs or directories (default: all)")
    parser.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 2)
    args = parser.parse_args()

    jar = Path(os.environ.get("RARS_JAR", DEFAULT_JAR)).expanduser()
    if shutil.which("java") is None or not jar.is_file():
        print(f"SKIP: needs java and the RARS jar ({jar}); set RARS_JAR", file=sys.stderr)
        return 0

    try:
        programs = collect_programs(args.targets)
    except FileNotFoundError as e:
        print(e, file=sys.stderr)
        return 2

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        results = list(pool.map(lambda p: check_program(jar, p), programs))

    counts = {"PASS": 0, "FAIL": 0, "SKIP": 0}
    for path, (verdict, details) in zip(programs, results, strict=True):
        counts[verdict] += 1
        try:
            shown = path.resolve().relative_to(TESTS_DIR.parent)
        except ValueError:
            shown = path
        suffix = f"  ({details[0]})" if verdict == "SKIP" else ""
        print(f"{verdict}  {shown}{suffix}")
        if verdict == "FAIL":
            for d in details:
                print(f"      {d}")
    print(f"\n{counts['PASS']} passed, {counts['FAIL']} failed, {counts['SKIP']} skipped")
    return 1 if counts["FAIL"] else 0


if __name__ == "__main__":
    sys.exit(main())
