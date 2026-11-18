#!/usr/bin/env python3
"""Command-line checks that a test program cannot express.

  * the lab sheets' interface and figures: --single-cycle is the reference;
    --pipeline and --pipeline-forward (simulator lab sheets 2 and 3) run
    without waiting for input, the register lines match, and the summary line
    gives the sheets' reference figures; every --predictor gives lab sheet
    4's cycles, branches, mispredicts, jal, jalr and redirects (--lab 4 is
    the forward/2bit pipeline); lab sheet 5's FP programs run lab 5's
    pipeline under --hazard and match the oracle;
  * the statistics' CPI is cycles / instructions retired in both models, also
    after a fault (a faulting instruction uses a cycle but does not retire),
    and 0 before anything has retired;
  * --dump-mem may be given any number of times;
  * --max-cycles N stops a batch run after N clock cycles, in either model;
  * a bad option (a misspelt name, words of a comment on a RUN line) is
    reported on stderr and ignored, never an error;

Usage: python3 tests/check_cli.py
"""

from __future__ import annotations

import re
import subprocess
import sys

from run_tests import ROOT, RVSIM

MODELS = (["--model", "single"], ["--model", "pipeline"])
# the single-cycle model's statistics line, and the pipeline's block
STATS_LINE = re.compile(r"instructions retired = (\d+)   cycles = (\d+)   CPI = (\S+)")
STATS_BLOCK = re.compile(r"^retired += (\d+)\nCPI += (\S+)$", re.M)
STATUS_CYCLES = re.compile(r"^status = \S+\s+cycles = (\d+)", re.M)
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

# Lab sheet 4, section 9: each program's instructions retired, its cycles on
# lab sheet 2's pipeline (no prediction, so every jal costs 2 cycles too),
# then per predictor (cycles, mispredicts), then branches, jal and jalr.
LAB4_PREDICTORS = ("not-taken", "btfn", "1bit", "2bit")
LAB4_FIGURES = {
    "tests/t1_counted_loop.s": (37, 59, ((59, 9), (43, 1), (45, 2), (45, 2)), 10, 0, 0),
    "tests/t2_nested_loops.s": (52, 78, ((78, 11), (66, 5), (76, 10), (70, 7)), 16, 0, 0),
    "tests/t3_alternating.s": (50, 84, ((76, 11), (64, 5), (74, 10), (74, 10)), 16, 4, 0),
    "tests/t4_calls.s": (219, 344, ((278, 2), (278, 2), (280, 3), (278, 2)), 20, 33, 18),
}
# Lab sheet 5's four programs (rebuilt from the sheet: their timing figures
# are not pinned, since the reference implementation's sample tests in
# tests/reference/ are what the timing must match): instructions retired,
# and the fcsr line where the sheet gives it.
LAB5_PROGRAMS = {
    "tests/t1_fp_arith.s": (36, "fcsr =0x00000001  (frm=0  flags: NX)"),
    "tests/t2_conversions.s": (109, None),
    "tests/t3_special_values.s": (72, None),
    "tests/t4_fp_program.s": (133, None),
}
STATE_LINE = re.compile(r"^(?:[xf]\d.*|fcsr =.*)$", re.M)  # registers and fcsr
BLOCK_VALUE = re.compile(r"^([a-z]+(?: [a-z]+)?) += (\S+)", re.M)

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
    if m := STATS_LINE.search(out):
        retired, cycles, cpi = int(m.group(1)), int(m.group(2)), m.group(3)
    elif m := STATS_BLOCK.search(out):  # the pipeline's block, cycles in the status line
        s = STATUS_CYCLES.search(out)
        retired, cycles, cpi = int(m.group(1)), int(s.group(1)) if s else 0, m.group(2)
    else:
        return "no statistics line"
    want = f"{cycles / retired:.3f}" if retired else "0.000"
    return None if cpi == want else f"{m.group(0)!r}: CPI should be {want}"


def register_lines(out: str) -> list[str]:
    return [line for line in out.splitlines() if line.startswith("x")]


def check_lab_sheet() -> list[str]:
    """The lab sheets' commands give their reference figures: plain --batch is
    the single-cycle model, and --pipeline / --pipeline-forward run to the end
    without input, leave the same registers and print the sheet's line."""
    problems = []
    for (program, option), (single, line) in LAB_SHEET_FIGURES.items():
        ref = rvsim(str(ROOT / program), "--batch", "--single-cycle").stdout
        m = STATUS_LINE.search(ref)
        if not m or int(m.group(1)) != single or "pipeline: " in ref:
            problems.append(f"{program} --single-cycle: not {single} cycles")
        pipe = rvsim(str(ROOT / program), option).stdout  # stdin at EOF
        if "(sim)" in pipe:
            problems.append(f"{program} {option}: started the interactive debugger")
            continue
        if register_lines(pipe) != register_lines(ref) or not register_lines(ref):
            problems.append(f"{program}: {option} registers differ from --single-cycle")
        got = next((ln for ln in pipe.splitlines() if ln.startswith("pipeline: ")), None)
        if got != line:
            problems.append(f"{program} {option}:\n       got  {got}\n       want {line}")
    return problems


def block_values(out: str) -> dict[str, str]:
    """The pipeline statistics block, as {name: value}."""
    return dict(BLOCK_VALUE.findall(out))


def check_lab_sheet_4() -> list[str]:
    """Lab sheet 4's tables: plain --batch is the forward/2bit pipeline, and
    each predictor gives the sheet's figures and the oracle's registers."""
    problems = []
    for program, (retired, lab2, per_bp, branches, jal, jalr) in LAB4_FIGURES.items():
        path = str(ROOT / program)
        ref = rvsim(path, "--batch", "--single-cycle").stdout
        m = STATUS_LINE.search(ref)
        if not m or int(m.group(1)) != retired:
            problems.append(f"{program} --single-cycle: not {retired} cycles")
        runs = [("--lab 4", ["--lab", "4"], per_bp[3])]
        runs.append(("lab 2", ["--predictor", "static-nt"], None))
        for bp, fig in zip(LAB4_PREDICTORS, per_bp, strict=True):
            runs.append((bp, ["--predictor", bp], fig))
        for name, args, fig in runs:
            out = rvsim(path, "--batch", *args).stdout
            v = block_values(out)
            m = STATUS_LINE.search(out)
            got_cycles = int(m.group(1)) if m else None
            if register_lines(out) != register_lines(ref):
                problems.append(f"{program} {name}: registers differ from --single-cycle")
            if fig is None:  # lab sheet 2's pipeline: only the cycles are given
                if got_cycles != lab2:
                    problems.append(f"{program} {name}: {got_cycles} cycles, want {lab2}")
                continue
            if args == ["--lab", "4"] and "hazard unit 'forward', predictor '2bit'" not in out:
                problems.append(f"{program}: --lab 4 is not the forward/2bit pipeline")
            want = {
                "cycles": fig[0], "retired": retired, "branches": branches,
                "mispredicts": fig[1], "jal": jal, "jalr": jalr, "redirects": fig[1] + jalr,
            }  # fmt: skip
            got = {k: int(v[k]) if k in v else None for k in want}
            got["cycles"] = got_cycles
            if got != want:
                bad = ", ".join(f"{k} {got[k]} (want {want[k]})" for k in want if got[k] != want[k])
                problems.append(f"{program} {name}: {bad}")
    return problems


def check_lab_sheet_5() -> list[str]:
    """Lab sheet 5's programs: --hazard on an FP program is lab 5's pipeline
    (forward or stall, the 2-bit predictor), and both units leave the
    oracle's registers and fcsr."""
    problems = []
    for program, (retired, fcsr) in LAB5_PROGRAMS.items():
        path = str(ROOT / program)
        ref = rvsim(path, "--batch", "--single-cycle", "--fregs").stdout
        m = STATUS_LINE.search(ref)
        if not m or int(m.group(1)) != retired:
            problems.append(f"{program} --single-cycle: not {retired} cycles")
        state = STATE_LINE.findall(ref)
        if fcsr and fcsr not in ref.splitlines():
            problems.append(f"{program} --single-cycle: no line {fcsr!r}")
        for hazard in ("forward", "stall"):
            out = rvsim(path, "--batch", "--hazard", hazard, "--fregs").stdout
            if STATE_LINE.findall(out) != state:
                problems.append(f"{program} {hazard}: registers or fcsr differ from the oracle")
            if f"hazard unit '{hazard}', predictor '2bit'" not in out:
                problems.append(f"{program} --hazard {hazard}: not lab 5's pipeline")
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
    """A bad option never stops a run (the course's evaluator scores a run
    that exits with an error as 0%): a misspelt name, or the words of a
    comment left on a "# RUN:" line, are reported on stderr and ignored."""
    problems = []
    program = str(ROOT / "tests/sample1_sum_loop.s")
    for model in MODELS:
        for option in (
            ["--hazard", "forwrding"],
            ["--predictor", "nottaken"],
            ["--bp", "2-bit"],
            ["--bp=gshare2"],
            ["--hazard", "stall", "#", "no", "forwarding"],
        ):
            proc = rvsim(program, "--batch", *model, *option)
            ref = rvsim(program, "--batch", *model, *option[:2])
            bad = option[-1].partition("=")[2] or option[-1]
            shown = " ".join(option)
            if proc.returncode != 0 or f"'{bad}'" not in proc.stderr:
                problems.append(f"{model[1]} {shown}: exit code {proc.returncode}, no warning")
            elif "status = ECALL_EXIT" not in proc.stdout:
                problems.append(f"{model[1]} {shown}: the run did not go on")
            elif "#" in option and proc.stdout != ref.stdout:
                problems.append(f"{model[1]} {shown}: the options before the comment were lost")
    return problems


def check_max_cycles() -> list[str]:
    """--max-cycles N stops a batch run after N clock cycles in either model
    (the reference ui/'s run_batch), status RUNNING, and says so."""
    problems = []
    for model in MODELS:
        loop = str(ROOT / "tests/cli/endless_loop.s")
        out = rvsim(loop, "--batch", "--max-cycles", "242", *model)
        if "status = RUNNING   cycles = 242" not in out.stdout or (
            "  -> stopped: reached max cycle limit (242)" not in out.stdout
        ):
            problems.append(f"{model[1]}: did not stop at cycle 242")
    return problems


def check_print_ecall_no_stall() -> list[str]:
    """A read of a0 right after a print ecall does not stall (only an ecall
    that returns a value in a0 or fa0 makes its readers wait)."""
    out = rvsim(str(ROOT / "tests/cli/print_then_use.s"), "--batch").stdout
    if not re.search(r"^stalls += 0$", out, re.M) or "x10/a0  =0x00000006" not in out:
        return ["a print ecall stalls the next reader of a0, or a0 is wrong"]
    return []


CHECKS = [
    check_lab_sheet,
    check_lab_sheet_4,
    check_lab_sheet_5,
    check_cpi,
    check_dump_mem,
    check_bad_names,
    check_max_cycles,
    check_print_ecall_no_stall,
]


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
