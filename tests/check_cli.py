#!/usr/bin/env python3
"""Command-line checks that a test program cannot express.

  * the lab sheets' interface and figures (simulator lab sheets 2 and 3):
    plain --batch is the single-cycle reference, --pipeline and
    --pipeline-forward run without waiting for input, the register lines
    match, and the summary line gives the sheets' reference figures;
  * the statistics' CPI is cycles / instructions retired in both models, also
    after a fault (a faulting instruction uses a cycle but does not retire),
    and 0 before anything has retired;
  * --dump-mem may be given any number of times;
  * an unknown --hazard or --bp name is a usage error with either model, before
    anything is printed on stdout.

Usage: python3 tests/check_cli.py
"""

from __future__ import annotations

import re
import subprocess
import sys

from run_tests import ROOT, RVSIM

MODELS = (["--model", "single"], ["--model", "pipeline"])
STATS_LINE = re.compile(r"instructions retired = (\d+)   cycles = (\d+)   CPI = (\S+)")
# a normal exit, and faults in a load and in a CSR access
# The lab sheets' reference figures, as the summary line the pipeline prints
# (lab sheet 3, section 8). Stalling (--pipeline) is lab sheet 2's policy:
# "naive 3-latch stalling, branches resolved in EX"; forwarding
# (--pipeline-forward) adds lab sheet 3's forwarding unit and load-use
# detection. Each entry: the single-cycle cycle count, then the line.
# no_hazards.s is lab sheet 2's ideal-pipeline example (plus an exit).
LAB_SHEET_FIGURES = {
    ("tests/micro.s", "--pipeline"): (
        5,
        "pipeline: mode=stall cycles=15 retired=5 stalls=6 flushes=0 CPI=3.000"
        " fwd_ex=0 fwd_mem=0 load_use=0",
    ),
    ("tests/sample1_sum_loop.s", "--pipeline"): (
        53,
        "pipeline: mode=stall cycles=108 retired=53 stalls=40 flushes=11 CPI=2.038"
        " fwd_ex=0 fwd_mem=0 load_use=0",
    ),
    ("tests/sample2_mem_and_branches.s", "--pipeline"): (
        13,
        "pipeline: mode=stall cycles=26 retired=13 stalls=8 flushes=1 CPI=2.000"
        " fwd_ex=0 fwd_mem=0 load_use=0",
    ),
    ("tests/sample4_data_hazards.s", "--pipeline"): (
        29,
        "pipeline: mode=stall cycles=69 retired=29 stalls=35 flushes=1 CPI=2.379"
        " fwd_ex=0 fwd_mem=0 load_use=0",
    ),
    ("docs/examples/no_hazards.s", "--pipeline"): (
        7,
        "pipeline: mode=stall cycles=11 retired=7 stalls=0 flushes=0 CPI=1.571"
        " fwd_ex=0 fwd_mem=0 load_use=0",
    ),
    ("tests/micro.s", "--pipeline-forward"): (
        5,
        "pipeline: mode=forward cycles=9 retired=5 stalls=0 flushes=0 CPI=1.800"
        " fwd_ex=2 fwd_mem=1 load_use=0",
    ),
    ("tests/sample1_sum_loop.s", "--pipeline-forward"): (
        53,
        "pipeline: mode=forward cycles=68 retired=53 stalls=0 flushes=11 CPI=1.283"
        " fwd_ex=13 fwd_mem=11 load_use=0",
    ),
    ("tests/sample2_mem_and_branches.s", "--pipeline-forward"): (
        13,
        "pipeline: mode=forward cycles=18 retired=13 stalls=0 flushes=1 CPI=1.385"
        " fwd_ex=2 fwd_mem=2 load_use=0",
    ),
    ("tests/sample4_data_hazards.s", "--pipeline-forward"): (
        29,
        "pipeline: mode=forward cycles=36 retired=29 stalls=2 flushes=1 CPI=1.241"
        " fwd_ex=9 fwd_mem=7 load_use=2",
    ),
}
STATUS_LINE = re.compile(r"status = ECALL_EXIT   cycles = (\d+)")

CPI_PROGRAMS = [
    "tests/sample1_sum_loop.s",
    "tests/programs/errors/load_out_of_range.s",
    "tests/programs/errors/csr_write_readonly.s",
]


def rvsim(*args: str, commands: str = "") -> subprocess.CompletedProcess:
    return subprocess.run(
        [str(RVSIM), *args], input=commands, capture_output=True, text=True, timeout=60
    )


def cpi_problem(out: str) -> str | None:
    """What is wrong with the statistics line's CPI, if anything."""
    m = STATS_LINE.search(out)
    if not m:
        return "no statistics line"
    retired, cycles = int(m.group(1)), int(m.group(2))
    want = f"{cycles / retired:.3f}" if retired else "0.000"
    return None if m.group(3) == want else f"{m.group(0)!r}: CPI should be {want}"


def register_lines(out: str) -> list[str]:
    return [line for line in out.splitlines() if line.startswith("x")]


def check_lab_sheet() -> list[str]:
    """The lab sheets' commands give their reference figures: plain --batch is
    the single-cycle model, and --pipeline / --pipeline-forward run to the end
    without input, leave the same registers and print the sheet's line."""
    problems = []
    for (program, option), (single, line) in LAB_SHEET_FIGURES.items():
        ref = rvsim(str(ROOT / program), "--batch").stdout
        m = STATUS_LINE.search(ref)
        if not m or int(m.group(1)) != single or "pipeline ---" in ref:
            problems.append(f"{program} --batch: not the single-cycle model's {single} cycles")
        pipe = rvsim(str(ROOT / program), option).stdout  # stdin at EOF
        if "(sim)" in pipe:
            problems.append(f"{program} {option}: started the interactive debugger")
            continue
        if register_lines(pipe) != register_lines(ref) or not register_lines(ref):
            problems.append(f"{program}: {option} registers differ from --batch")
        got = next((ln for ln in pipe.splitlines() if ln.startswith("pipeline: ")), None)
        if got != line:
            problems.append(f"{program} {option}:\n       got  {got}\n       want {line}")
    return problems


def check_cpi() -> list[str]:
    """CPI = cycles / instructions retired, in both models."""
    problems = []
    for program in CPI_PROGRAMS:
        for model in MODELS:
            out = rvsim(str(ROOT / program), "--batch", "--stats", *model).stdout
            if problem := cpi_problem(out):
                problems.append(f"{program} {model[1]}: {problem}")
    for model in MODELS:  # the debugger's 'stats' before the first step
        out = rvsim(str(ROOT / CPI_PROGRAMS[0]), *model, commands="stats\nquit\n").stdout
        if problem := cpi_problem(out):
            problems.append(f"'stats' at cycle 0 {model[1]}: {problem}")
    return problems


def check_dump_mem() -> list[str]:
    """Every --dump-mem range is printed, in order."""
    problems = []
    want = [4 * i for i in range(20)]
    args = [a for addr in want for a in ("--dump-mem", hex(addr), "4")]
    for model in MODELS:
        out = rvsim(str(ROOT / "tests/sample1_sum_loop.s"), "--batch", *model, *args).stdout
        shown = [int(addr, 16) for addr in re.findall(r"memory 0x([0-9a-f]{8})", out)]
        if shown != want:
            problems.append(f"{model[1]}: {len(shown)} of {len(want)} ranges printed")
    return problems


def check_bad_names() -> list[str]:
    """Misspelt pipeline options are rejected while the options are parsed."""
    problems = []
    for model in MODELS:
        for option in (["--hazard", "forwrding"], ["--bp", "2-bit"], ["--bp=gshare2"]):
            proc = rvsim(str(ROOT / "tests/sample1_sum_loop.s"), "--batch", *model, *option)
            name = option[-1].partition("=")[2] or option[-1]
            if (
                proc.returncode != 1
                or proc.stdout
                or f"'{name}'" not in proc.stderr
                or "usage:" not in proc.stderr
            ):
                shown = " ".join(option)
                problems.append(
                    f"{model[1]} {shown}: exit code {proc.returncode},"
                    f" {len(proc.stdout)} bytes on stdout, stderr {proc.stderr[:60]!r}"
                )
    return problems


CHECKS = [check_lab_sheet, check_cpi, check_dump_mem, check_bad_names]


def main() -> int:
    if not RVSIM.exists():
        print(f"{RVSIM} not found: run make first", file=sys.stderr)
        return 2
    failed = 0
    for check in CHECKS:
        problems = check()
        if problems:
            failed += 1
            print(f"FAIL {check.__name__}")
            for line in problems:
                print(f"     {line}")
    print(f"{len(CHECKS) - failed}/{len(CHECKS)} command-line checks passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
