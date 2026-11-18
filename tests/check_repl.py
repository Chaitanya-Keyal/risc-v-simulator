#!/usr/bin/env python3
"""Debugger check: a breakpoint stops every execution model in the same state.

The debugger's 'run' stops before the instruction at a breakpoint executes,
once everything before it has completed. The pipeline completes instructions
out of order (a divide finishes long after the independent instructions behind
it), so its ID stage holds the instruction at a breakpoint until nothing older
is in flight. For each case below, this script pipes the same commands into
the debugger under every configuration of run_tests.py -- the breakpoints,
then 'run', 'regs', 'fregs', 'stats' and 'mem' until the program ends -- and
requires every command's output to equal the single-cycle model's, except for
cycle counts ('stats' is compared on the number of instructions retired).

Some cases first 'step' the pipeline a few clock cycles, so that 'run' starts
with instructions in flight. The single-cycle model then steps as many
instructions as the pipeline has committed by then, and 'regs' must agree
before the breakpoints are set.

Usage: python3 tests/check_repl.py [-k SUBSTRING] [-j JOBS] [-v]
"""

from __future__ import annotations

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
from dataclasses import dataclass

from run_tests import CONFIGS, ROOT, RVSIM

EVERY = None  # a breakpoint at every instruction the program executes
MAX_BREAKPOINTS = 64  # the debugger's limit (ui/cli_display.c)
PROMPT = "(sim) "


@dataclass
class Case:
    program: str  # relative to the repository root
    breaks: list[int] | None  # addresses, or EVERY
    mem: tuple[int, int] | None = None  # the range 'mem' shows at every stop
    steps: int = 0  # clock cycles the pipeline steps before the breakpoints


CASES = [
    # out-of-order completion behind a divide, stores, the FP units, a loop
    Case("tests/repl/divide_overtaken.s", [0x08, 0x0C, 0x10, 0x18]),
    Case("tests/repl/store_at_breakpoint.s", [0x10, 0x18], mem=(0x30, 8)),
    Case("tests/repl/fp_units.s", [0x20, 0x28, 0x34]),
    Case("tests/repl/factorial_loop.s", [0x0C, 0x20]),
    # 'run' after 'step': a breakpoint on an instruction that has not issued
    # yet still stops it (sample1 with docs/notes/demo.md's commands)
    Case("tests/repl/step_then_run.s", [0x14, 0x1C], steps=6),
    Case("tests/sample1_sum_loop.s", [0x14], steps=6),
    # a stop before every instruction of some regression programs
    Case("tests/programs/hazards/long_latency.s", EVERY, mem=(0x00, 20)),
    Case("tests/programs/hazards/fp_chain.s", EVERY),
    Case("tests/programs/memory/stores.s", EVERY, mem=(0x00, 16)),
    Case("tests/programs/memory/stack_locals.s", EVERY, mem=(0xFFFFFFE0, 32)),
    Case("tests/programs/fp/flags_accrual.s", EVERY),
    Case("tests/programs/control/jumps.s", EVERY),
    Case("tests/programs/syscalls/print_basic.s", EVERY),
    Case("docs/examples/precise_fault.s", EVERY),
]

# the reference ui/'s trace line for the single-cycle model: "[cycle     1] PC 0x00000000"
TRACE_PC = re.compile(r"^\[cycle +\d+\] PC 0x([0-9a-f]{8})", re.MULTILINE)
RETIRED = re.compile(r"^(?:instructions )?retired += (\d+)", re.M)
CYCLES = re.compile(r"cycles = \d+")


class SessionError(Exception):
    pass


def simulate(args: list[str], commands: str = "") -> str:
    proc = subprocess.run(
        [str(RVSIM), *args], input=commands, capture_output=True, text=True, timeout=60
    )
    if proc.returncode != 0:
        raise SessionError(f"exit code {proc.returncode}: {proc.stderr.strip()}")
    return proc.stdout


def executed_addresses(program: str) -> list[int]:
    """Every address the single-cycle model executes, in order of first use."""
    trace = simulate([program, "--batch", "--single-cycle", "--trace"])
    return list(dict.fromkeys(int(pc, 16) for pc in TRACE_PC.findall(trace)))


def session(program: str, config_args: list[str], commands: list[str]) -> list[str]:
    """Runs the debugger; returns the output of each command, in order."""
    out = simulate([program, *config_args], "".join(c + "\n" for c in commands))
    outputs = out.split(PROMPT)[1:]  # the banner comes before the first prompt
    if len(outputs) != len(commands):
        raise SessionError(f"{len(outputs)} prompts for {len(commands)} commands")
    return outputs


def comparable(command: str, output: str) -> str:
    """The part of a command's output that every model must print alike."""
    if command == "stats":
        m = RETIRED.search(output)
        return f"retired = {m.group(1)}" if m else output
    return CYCLES.sub("cycles = ?", output)


def first_difference(a: str, b: str) -> str:
    for x, y in zip(a.splitlines(), b.splitlines(), strict=False):
        if x != y:
            return f"{x.strip()!r} vs {y.strip()!r}"
    return f"{len(a.splitlines())} vs {len(b.splitlines())} lines"


def script(
    program: str, case: Case, breaks: list[int], ref_args: list[str], stepped: int
) -> list[str]:
    """The debugger commands for a case: 'step' and 'regs' if it steps first, the
    breakpoints, then 'run' and the state dumps as many times as the reference
    model takes to end the program."""
    at_stop = ["regs", "fregs", "stats"]
    if case.mem:
        at_stop.append(f"mem 0x{case.mem[0]:x} {case.mem[1]}")
    # every run executes at least one instruction, so this many reach the end
    retired = RETIRED.search(simulate([program, "--batch", "--single-cycle", "--stats"]))
    runs = int(retired.group(1)) + 1
    commands = [f"step {stepped}", "regs"] if case.steps else []
    commands += [f"break 0x{b:x}" for b in breaks] + ["run", *at_stop] * runs
    outputs = session(program, ref_args, [*commands, "quit"])
    for i, (command, out) in enumerate(zip(commands, outputs, strict=False)):
        if command == "run" and "status = RUNNING" not in out:
            return [*commands[: i + 1 + len(at_stop)], "quit"]
    raise SessionError(f"the program did not end within {runs} runs")


def retired_after(program: str, config_args: list[str], cycles: int) -> int:
    """How many instructions the pipeline has committed after 'step cycles'."""
    out = session(program, config_args, [f"step {cycles}", "stats", "quit"])[1]
    return int(RETIRED.search(out).group(1))


def check_case(case: Case, configs: list[tuple[str, list[str]]]) -> list[str]:
    program = str(ROOT / case.program)
    (ref_name, ref_args), *others = configs
    try:
        breaks = executed_addresses(program) if case.breaks is EVERY else case.breaks
        if len(breaks) > MAX_BREAKPOINTS:
            return [f"{len(breaks)} breakpoints, the debugger takes {MAX_BREAKPOINTS}"]
        references = {}  # instructions the reference model steps -> its session
        failures = []
        for name, args in others:
            # 'step' counts clock cycles in the pipeline and instructions in the
            # reference model, which steps those the pipeline has committed
            stepped = retired_after(program, args, case.steps) if case.steps else 0
            if stepped not in references:
                commands = script(program, case, breaks, ref_args, stepped)
                references[stepped] = commands, session(program, ref_args, commands)
            commands, ref = references[stepped]
            if not any("hit breakpoint" in out for out in ref):
                return [f"[{ref_name}] no breakpoint was hit"]
            mine = [f"step {case.steps}", *commands[1:]] if case.steps else commands
            got = session(program, args, mine)
            runs = 0
            for command, want, have in zip(commands, ref, got, strict=True):
                runs += command == "run"
                if command.startswith("step"):
                    continue  # a different count; the 'regs' after it must agree
                a, b = comparable(command, want), comparable(command, have)
                if a != b:
                    diff = first_difference(a, b)
                    failures.append(f"[{name}] after run {runs}, '{command}': {diff}")
                    break
        return failures
    except (SessionError, subprocess.TimeoutExpired) as e:
        return [str(e)]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("-k", dest="pattern", help="only cases whose program path contains this")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("-v", "--verbose", action="store_true", help="list passing cases too")
    args = ap.parse_args()

    if not RVSIM.exists():
        print(f"{RVSIM} not found: run make first", file=sys.stderr)
        return 2
    cases = [c for c in CASES if not args.pattern or args.pattern in c.program]

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = {pool.submit(check_case, c, CONFIGS): c for c in cases}
        for future in concurrent.futures.as_completed(futures):
            program = futures[future].program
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
    print(
        f"{len(cases) - failed}/{len(cases)} debugger sessions matched the single-cycle model"
        f" under {len(CONFIGS) - 1} pipeline configurations"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
