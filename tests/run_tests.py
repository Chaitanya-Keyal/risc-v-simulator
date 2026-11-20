#!/usr/bin/env python3
"""Runs the test programs under every model of the simulator.

Each program in tests/programs/ runs under the single-cycle model and
under every hazard unit x branch predictor combination of the pipeline
(13 runs). Then:

  * in every model that handles hazards (single-cycle, and the pipeline
    with the stall and the forward unit) the program must end as its
    annotations say (tests/annotations.py): registers, flags, status and
    output;
  * those models must agree with the single-cycle one on everything: all
    x and f registers, fcsr, pc, status and the output, and the pipeline
    must retire as many instructions as the single-cycle model executes;
  * the counters of every pipeline run must add up (simlib.counter_problems)
    and equal the values the program pins with @expect-counters;
  * without a hazard unit (--hazard none) the results are wrong by design,
    so only the counters are checked: the run must still end in a dump.

Usage: python3 tests/run_tests.py [-v] [--quick] [program.s or directory ...]
"""

from __future__ import annotations

import argparse
import fnmatch
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import simlib
from annotations import Expectations, collect_programs, parse_annotations
from simlib import FP_ABI, INT_ABI, ROOT, Dump

QUICK = ("single-cycle", "none/2bit", "stall/2bit", "forward/2bit")


def handles_hazards(config: str) -> bool:
    return not config.startswith("none/")


def expectation_problems(dump: Dump, exp: Expectations) -> list[str]:
    """Where the final state is not what the program's annotations say."""
    problems = []
    if dump.status != exp.status:
        detail = f" ({dump.detail})" if dump.detail else ""
        problems.append(f"status {dump.status}{detail}, expected {exp.status}")
    for reg, want in sorted(exp.regs.items()):
        if dump.regs[reg] != want:
            problems.append(f"{INT_ABI[reg]} = 0x{dump.regs[reg]:08x}, expected 0x{want:08x}")
    for reg, want in sorted(exp.fregs.items()):
        if dump.fregs[reg] != want:
            problems.append(f"{FP_ABI[reg]} = 0x{dump.fregs[reg]:08x}, expected 0x{want:08x}")
    if exp.fflags is not None and dump.fcsr & 0x1F != exp.fflags:
        problems.append(f"fflags = 0x{dump.fcsr & 0x1F:02x}, expected 0x{exp.fflags:02x}")
    if exp.output is not None and dump.output != exp.output:
        problems.append(f"printed {dump.output!r}, expected {exp.output!r}")
    return problems


def difference(dump: Dump, oracle: Dump) -> str | None:
    """The first few things in which a run differs from the single-cycle one."""
    diffs = [
        f"{INT_ABI[i]} = 0x{dump.regs[i]:08x} (0x{oracle.regs[i]:08x})"
        for i in range(32)
        if dump.regs[i] != oracle.regs[i]
    ]
    diffs += [
        f"{FP_ABI[i]} = 0x{dump.fregs[i]:08x} (0x{oracle.fregs[i]:08x})"
        for i in range(32)
        if dump.fregs[i] != oracle.fregs[i]
    ]
    for name in ("fcsr", "pc"):
        got, want = getattr(dump, name), getattr(oracle, name)
        if got != want:
            diffs.append(f"{name} = 0x{got:08x} (0x{want:08x})")
    if dump.status != oracle.status:
        diffs.append(f"status {dump.status} ({oracle.status})")
    if dump.output != oracle.output:
        diffs.append(f"printed {dump.output!r} ({oracle.output!r})")
    if not diffs:
        return None
    more = f" and {len(diffs) - 4} more" if len(diffs) > 4 else ""
    return "differs from single-cycle (in brackets): " + ", ".join(diffs[:4]) + more


def check_program(path: Path, configs: list[tuple[str, list[str]]]) -> list[str]:
    """Runs one program under every configuration; returns what is wrong."""
    try:
        exp = parse_annotations(path)
    except ValueError as e:
        return [str(e)]
    names = [name for name, _ in simlib.configurations()]
    unknown = [pattern for pattern in exp.counters if not fnmatch.filter(names, pattern)]
    if unknown:
        return [f"@expect-counters matches no configuration: {', '.join(unknown)}"]

    problems = []
    oracle: Dump | None = None
    for name, options in configs:
        r = simlib.run(path, options + exp.args)
        if r.problem:
            problems.append(f"[{name}] {r.problem}")
            if r.returncode == 1:  # it does not assemble: the same in every model
                break
            continue
        found = []
        if handles_hazards(name):
            found += expectation_problems(r.dump, exp)
            if name == "single-cycle":
                oracle = r.dump
            elif oracle is not None:
                diff = difference(r.dump, oracle)
                if diff:
                    found.append(diff)
                executed = oracle.counters["cycles"]
                if oracle.status == "ECALL_EXIT" and r.dump.counters["retired"] != executed:
                    found.append(
                        f"retired = {r.dump.counters['retired']}, but the single-cycle model"
                        f" executed {executed}"
                    )
        found += simlib.counter_problems(r.dump)
        for pattern, wanted in exp.counters.items():
            if not fnmatch.fnmatchcase(name, pattern):
                continue
            for counter, want in wanted.items():
                got = r.dump.counters.get(counter)
                if got != want:
                    found.append(f"{counter} = {got}, expected {want}")
        problems += [f"[{name}] {p}" for p in found]
    return problems


def display_name(path: Path) -> Path:
    """The path relative to the repository, if it is inside it."""
    try:
        return path.resolve().relative_to(ROOT)
    except ValueError:
        return path


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("targets", nargs="*", help="programs or directories (default: tests/programs)")
    ap.add_argument("-v", "--verbose", action="store_true", help="name every program")
    ap.add_argument("--quick", action="store_true", help="4 configurations instead of 13")
    a = ap.parse_args()

    if not simlib.RVSIM.exists():
        print("error: ./rvsim not found: run make first")
        return 2
    configs = simlib.configurations()
    if a.quick:
        configs = [c for c in configs if c[0] in QUICK]
    programs = collect_programs(a.targets)
    if not programs:
        print("error: no programs found")
        return 2

    with ThreadPoolExecutor() as pool:
        results = list(pool.map(lambda p: check_program(p, configs), programs))

    failed = 0
    for path, problems in zip(programs, results, strict=True):
        shown = display_name(path)
        if problems:
            failed += 1
            print(f"FAIL {shown}")
            for p in problems:
                print(f"       {p}")
        elif a.verbose:
            print(f"ok   {shown}")
    print(
        f"{len(programs) - failed}/{len(programs)} programs passed under"
        f" {len(configs)} configurations each"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
