#!/usr/bin/env python3
"""Regression suite for the simulator.

Every program under tests/programs/ (plus the handout samples in tests/ and the
examples in docs/examples/) is run
in batch mode under every execution model:

  * the single-cycle model (the reference),
  * the pipeline with each hazard unit (stall, forward) and each branch
    predictor (not-taken, btfn, 1bit, 2bit, static-nt, static-t, gshare),
  * the pipeline with multi-cycle functional units (Hennessy & Patterson's
    latencies, and an unusual setting),
  * the labs' own command lines: plain --batch (lab 2) and --hazard alone
    (lab 3), and
    with lab sheets 2 and 3's 1-cycle mispredict penalty.

Each run is checked against the expectations written in the program's
comments (see tests/programs/README.md), and all runs of a program must end in
exactly the same architectural state: registers, FP registers, fcsr, pc,
status, program output and number of retired instructions. Timing (cycle
counts) is allowed to differ -- that is the whole point of the models -- but
every pipeline run that ends normally must satisfy the lab sheets' identity
cycles = retired + stalls + flushes + 4 (flushes: the cycles lost to
redirects, 2 or 1 per redirect).

A program's @args come after each configuration's own options. --latency only
changes the units it names, so "@args --latency int=10" runs every pipeline
configuration with a 10-cycle integer unit on top of its other latencies (the
single-cycle model ignores it).

A program with @expect-error is one the assembler must reject: every run has
to fail at once with an "assembly error" whose message contains the text
(status ASSEMBLY_ERROR), never crash, hang or assemble.

Usage: python3 tests/run_tests.py [-k SUBSTRING] [--quick] [-j JOBS] [-v] [files...]
"""

from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

from annotations import FP_ABI, INT_ABI, PROGRAMS_DIR, TESTS_DIR, parse_annotations

ROOT = TESTS_DIR.parent
RVSIM = ROOT / "rvsim"

PREDICTORS = ["not-taken", "btfn", "1bit", "2bit", "static-nt", "static-t", "gshare"]
FORWARD_2BIT = ["--model", "pipeline", "--hazard", "forward", "--predictor", "2bit"]
STALL_STATIC_NT = ["--model", "pipeline", "--hazard", "stall", "--predictor", "static-nt"]
CONFIGS: list[tuple[str, list[str]]] = [("single", ["--model", "single"])]
CONFIGS += [
    (f"pipe/{hazard}/{bp}", ["--model", "pipeline", "--hazard", hazard, "--predictor", bp])
    for hazard in ("stall", "forward")
    for bp in PREDICTORS
]
CONFIGS += [
    # Hennessy & Patterson's multi-cycle units (lab sheet 5 uses 1 cycle each)
    ("pipe/hp-units", [*FORWARD_2BIT, "--latency", "hp"]),
    ("pipe/odd-units", [*FORWARD_2BIT, "--latency", "fpadd=2,mul=3,div=5"]),
    # lab sheets 2 and 3: a redirect from EX costs 1 cycle, not 2
    ("pipe/stall/static-nt/1", [*STALL_STATIC_NT, "--mispredict-penalty", "1"]),
    # the labs' own command lines (see pick_lab() in main.c): plain --batch
    # is lab 2's pipeline with no hazard handling, or the single-cycle model
    # when the program needs hazard handling; --hazard alone is lab 3's
    ("lab2/plain", []),
    ("lab3/forward", ["--hazard", "forward"]),
    ("lab3/stall", ["--hazard", "stall"]),
    ("pipe/forward/gshare/1", [*FORWARD_2BIT[:-1], "gshare", "--mispredict-penalty", "1"]),
]
QUICK = {"single", "pipe/forward/2bit", "pipe/stall/static-nt/1"}

REG_HEADER = "---------------------------- registers ----------------------------"


# --------------------------------------------------------------------------
# Running the simulator and reading its output
# --------------------------------------------------------------------------


@dataclass
class RunResult:
    ok: bool
    error: str = ""
    output: str = ""
    regs: list[int] = field(default_factory=lambda: [0] * 32)
    fregs: list[int] = field(default_factory=lambda: [0] * 32)
    fcsr: int = 0
    pc: int = 0
    status: str = ""
    fault: str = ""
    instret: int | None = None
    mem: dict[int, int] = field(default_factory=dict)
    cycles: int = 0
    stalls: int | None = None  # pipeline only
    flushes: int | None = None

    def state(self, varies: set[int] = frozenset()) -> tuple:
        """Everything that must be identical across execution models."""
        regs = [0 if i in varies else v for i, v in enumerate(self.regs)]
        return (
            tuple(regs),
            tuple(self.fregs),
            self.fcsr,
            self.pc,
            self.status,
            self.fault,
            self.output,
            self.instret,
            tuple(sorted(self.mem.items())),
        )


def parse_output(text: str) -> RunResult:
    res = RunResult(ok=True)
    first_newline = text.find("\n")
    header = text.find("\n" + REG_HEADER)
    if first_newline < 0 or header < 0:
        return RunResult(ok=False, error="unparseable output:\n" + text[-2000:])
    res.output = text[first_newline + 1 : header]
    tail = text[header:]
    for idx, value in re.findall(r"x(\d+)\s*/\S+\s*=0x([0-9a-f]{8})", tail):
        res.regs[int(idx)] = int(value, 16)
    fp_block = tail.find("fp registers")
    if fp_block >= 0:
        for idx, value in re.findall(r"f(\d+)\s*/\S+\s*=0x([0-9a-f]{8})", tail[fp_block:]):
            res.fregs[int(idx)] = int(value, 16)
        m = re.search(r"fcsr = ?0x([0-9a-f]{8})", tail)
        if m:
            res.fcsr = int(m.group(1), 16)
    m = re.search(r"pc = 0x([0-9a-f]{8})", tail)
    res.pc = int(m.group(1), 16) if m else -1
    m = re.search(r"status = (\S+)", tail)
    res.status = m.group(1) if m else "?"
    m = re.search(r"status = .*\n  -> (.*)", tail)
    res.fault = m.group(1) if m else ""
    m = re.search(r"^(?:instructions )?retired += (\d+)", tail, re.M)
    res.instret = int(m.group(1)) if m else None
    m = re.search(r"status = \S+\s+cycles = (\d+)", tail)
    res.cycles = int(m.group(1)) if m else 0
    m = re.search(
        r"^pipeline: mode=\S+ cycles=\d+ retired=\d+ stalls=(\d+) flushes=(\d+)", tail, re.M
    )
    if m:
        res.stalls, res.flushes = int(m.group(1)), int(m.group(2))
    for addr, data in re.findall(r"0x([0-9a-f]{8}): ((?:[0-9a-f?]{2} )+)", tail):
        octets = data.split()
        if len(octets) >= 4 and "??" not in octets[:4]:
            word = int("".join(reversed(octets[:4])), 16)
            res.mem[int(addr, 16)] = word
    return res


def run(program: Path, config_args: list[str], exp: dict) -> RunResult:
    cmd = [str(RVSIM), str(program), "--batch", "--stats", *config_args, *exp["args"]]
    for addr in exp["mem"]:
        cmd += ["--dump-mem", hex(addr), "4"]
    feed = {"stdin": subprocess.DEVNULL} if exp["stdin"] is None else {"input": exp["stdin"]}
    try:
        proc = subprocess.run(cmd, check=False, capture_output=True, text=True, timeout=60, **feed)
    except subprocess.TimeoutExpired:
        return RunResult(ok=False, error="timed out")
    message = proc.stderr.strip()
    if exp["error"] is not None and proc.returncode == 1 and message.startswith("assembly error"):
        return RunResult(ok=True, status="ASSEMBLY_ERROR", fault=message)
    if proc.returncode != 0:
        return RunResult(ok=False, error=f"exit code {proc.returncode}: {message}")
    return parse_output(proc.stdout)


# --------------------------------------------------------------------------
# Checking
# --------------------------------------------------------------------------


def check_expectations(res: RunResult, exp: dict) -> list[str]:
    problems = []
    for idx, want in exp["regs"].items():
        if res.regs[idx] != want:
            problems.append(f"{INT_ABI[idx]} = 0x{res.regs[idx]:08x}, expected 0x{want:08x}")
    for idx, want in exp["fregs"].items():
        if res.fregs[idx] != want:
            problems.append(f"{FP_ABI[idx]} = 0x{res.fregs[idx]:08x}, expected 0x{want:08x}")
    if exp["fflags"] is not None and (res.fcsr & 0x1F) != exp["fflags"]:
        problems.append(f"fflags = 0x{res.fcsr & 0x1F:02x}, expected 0x{exp['fflags']:02x}")
    if res.status != exp["status"]:
        problems.append(f"status {res.status} ({res.fault}), expected {exp['status']}")
    elif exp["error"] is not None and exp["error"] not in res.fault:
        problems.append(f"message {res.fault!r}, expected one containing {exp['error']!r}")
    if exp["output"] is not None and res.output != exp["output"]:
        problems.append(f"output {res.output!r}, expected {exp['output']!r}")
    for addr, want in exp["mem"].items():
        got = res.mem.get(addr)
        if got != want:
            shown = "??" if got is None else f"0x{got:08x}"
            problems.append(f"mem[0x{addr:08x}] = {shown}, expected 0x{want:08x}")
    return problems


def check_cycle_identity(res: RunResult) -> list[str]:
    """The lab sheet's identity for a pipeline run that ends normally:
    every cycle retires an instruction, is lost to a stall or a flush, or
    is one of the 4 cycles before the first instruction reaches WB."""
    if res.stalls is None or res.status not in ("ECALL_EXIT", "HALTED"):
        return []
    total = res.instret + res.stalls + res.flushes + 4
    if res.cycles == total:
        return []
    return [
        f"cycles = {res.cycles}, but retired + stalls + flushes + 4 = "
        f"{res.instret} + {res.stalls} + {res.flushes} + 4 = {total}"
    ]


def describe_difference(a: RunResult, b: RunResult, varies: set[int]) -> str:
    for idx in range(32):
        if a.regs[idx] != b.regs[idx] and idx not in varies:
            return f"{INT_ABI[idx]}: 0x{a.regs[idx]:08x} vs 0x{b.regs[idx]:08x}"
    for idx in range(32):
        if a.fregs[idx] != b.fregs[idx]:
            return f"{FP_ABI[idx]}: 0x{a.fregs[idx]:08x} vs 0x{b.fregs[idx]:08x}"
    for name in ("fcsr", "pc", "status", "fault", "output", "instret", "mem"):
        if getattr(a, name) != getattr(b, name):
            return f"{name}: {getattr(a, name)!r} vs {getattr(b, name)!r}"
    return "?"


def test_program(program: Path, configs: list[tuple[str, list[str]]]) -> list[str]:
    try:
        exp = parse_annotations(program)
    except (ValueError, OSError) as e:
        return [f"bad annotations: {e}"]
    failures = []
    results = {}
    for name, args in configs:
        res = run(program, args, exp)
        if not res.ok:
            failures.append(f"[{name}] {res.error}")
            continue
        results[name] = res
        failures += [f"[{name}] {p}" for p in check_expectations(res, exp)]
        failures += [f"[{name}] {p}" for p in check_cycle_identity(res)]
    if results:
        ref_name, ref = next(iter(results.items()))
        for name, res in results.items():
            if res.state(exp["varies"]) != ref.state(exp["varies"]):
                diff = describe_difference(ref, res, exp["varies"])
                failures.append(f"[{name}] differs from [{ref_name}]: {diff}")
    return failures


def discover(paths: list[str]) -> list[Path]:
    if paths:
        found = []
        for p in (Path(x).resolve() for x in paths):
            found += sorted(p.rglob("*.s")) if p.is_dir() else [p]
        return found
    examples = TESTS_DIR.parent / "docs" / "examples"
    return (
        sorted(TESTS_DIR.glob("*.s"))
        + sorted(PROGRAMS_DIR.rglob("*.s"))
        + sorted(examples.glob("*.s"))
    )


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("paths", nargs="*", help="test files or directories (default: all)")
    ap.add_argument("-k", dest="pattern", help="only tests whose path contains this")
    ap.add_argument("--quick", action="store_true", help="3 configurations instead of all of them")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("-v", "--verbose", action="store_true", help="list passing tests too")
    args = ap.parse_args()

    if not RVSIM.exists():
        print(f"{RVSIM} not found: run make first", file=sys.stderr)
        return 2
    programs = [p for p in discover(args.paths) if not args.pattern or args.pattern in str(p)]
    configs = [c for c in CONFIGS if not args.quick or c[0] in QUICK]

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = {pool.submit(test_program, p, configs): p for p in programs}
        for future in concurrent.futures.as_completed(futures):
            path = futures[future]
            program = path.relative_to(ROOT) if path.is_relative_to(ROOT) else path
            problems = future.result()
            if problems:
                failed += 1
                print(f"FAIL {program}")
                for line in problems[:12]:
                    print(f"     {line}")
                if len(problems) > 12:
                    print(f"     ... and {len(problems) - 12} more")
            elif args.verbose:
                print(f"PASS {program}")
    total = len(programs)
    print(f"{total - failed}/{total} programs passed under {len(configs)} configurations each")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
