"""What the test scripts share: running ./rvsim and reading what it prints.

A --batch run prints, in this order:

    assembled 'prog.s' ok. entry point = 0x00000020
    <whatever the program prints>
    ---------------------------- registers ----------------------------
    x0 /zero=0x00000000  x8 /s0  =0x00000000  ...          (8 rows)
    ------------------------- fp registers ----------------------------
    f0 /ft0 =0x00000000  f8 /fs0 =0x3fc00000  ...          (8 rows)
    fcsr =0x00000011  (frm=0  flags: NV NX)
    pc = 0x000000c8
    status = ECALL_EXIT   cycles = 85
      -> <fault message, or "stopped: reached max cycle limit (N)">
    pipeline        = 5-stage, hazard unit 'forward', predictor '2bit'
    retired         = 69
    ...                                                    (pipeline only)
"""

from __future__ import annotations

import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RVSIM = ROOT / "rvsim"

HAZARDS = ("none", "stall", "forward")
PREDICTORS = ("not-taken", "btfn", "1bit", "2bit")

# Every counter of the statistics block; the evaluator grades all but forwards.
COUNTERS = (
    "cycles", "retired", "stalls", "forwards", "branches",
    "mispredicts", "jal", "jalr", "redirects", "squashed",
)  # fmt: skip
GRADED_COUNTERS = tuple(c for c in COUNTERS if c != "forwards")

INT_ABI = (
    "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2",
    "s0", "s1", "a0", "a1", "a2", "a3", "a4", "a5",
    "a6", "a7", "s2", "s3", "s4", "s5", "s6", "s7",
    "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6",
)  # fmt: skip
FP_ABI = (
    "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7",
    "fs0", "fs1", "fa0", "fa1", "fa2", "fa3", "fa4", "fa5",
    "fa6", "fa7", "fs2", "fs3", "fs4", "fs5", "fs6", "fs7",
    "fs8", "fs9", "fs10", "fs11", "ft8", "ft9", "ft10", "ft11",
)  # fmt: skip

RUN_TIMEOUT_S = 10  # the evaluator's limit for one run

_REGISTERS_HEADER = "---------------------------- registers ----------------------------\n"
_INT_REG = re.compile(r"\bx(\d+)\s*/\s*\w+\s*=\s*0x([0-9a-fA-F]{8})")
_FP_REG = re.compile(r"\bf(\d+)\s*/\s*\w+\s*=\s*0x([0-9a-fA-F]{8})")
_FCSR = re.compile(r"^fcsr\s*=\s*0x([0-9a-fA-F]{8})", re.M)
_PC = re.compile(r"^pc\s*=\s*0x([0-9a-fA-F]{8})", re.M)
_STATUS = re.compile(r"^status\s*=\s*(\S+)\s+cycles\s*=\s*(\d+)", re.M)
_DETAIL = re.compile(r"^  -> (.*)$", re.M)
_COUNTER = re.compile(r"^([a-z_]+)\s*=\s*(\d+)\s*$", re.M)


@dataclass
class Dump:
    """The final state printed by one --batch run."""

    regs: list[int]  # x0..x31
    fregs: list[int]  # f0..f31, raw bits
    fcsr: int
    pc: int
    status: str
    counters: dict[str, int]  # cycles, and the statistics block if there is one
    detail: str | None  # the "-> ..." line: a fault message, or the cycle limit
    output: str  # what the program itself printed

    def state(self) -> tuple:
        """Everything a correct model must agree on with every other."""
        return (tuple(self.regs), tuple(self.fregs), self.fcsr, self.pc, self.status, self.output)


@dataclass
class Run:
    """One execution of ./rvsim."""

    options: list[str]
    returncode: int | None  # None: it did not finish in time
    stdout: str = ""
    stderr: str = ""
    dump: Dump | None = field(default=None)  # None: there was nothing to parse

    @property
    def problem(self) -> str | None:
        """Why there is no dump, if there is none."""
        if self.returncode is None:
            return f"did not finish within {RUN_TIMEOUT_S} s"
        if self.returncode != 0:
            lines = (self.stderr.strip() or self.stdout.strip()).splitlines()
            return f"exit code {self.returncode}: {lines[-1] if lines else 'no output'}"
        if self.dump is None:
            return "the output is not a register dump"
        return None


def parse_dump(text: str) -> Dump | None:
    """The state in the output of a --batch run, or None if it has none."""
    head, sep, body = text.rpartition("\n" + _REGISTERS_HEADER)
    if not sep:
        return None
    regs = {int(n): int(v, 16) for n, v in _INT_REG.findall(body)}
    fregs = {int(n): int(v, 16) for n, v in _FP_REG.findall(body)}
    fcsr, pc, status = _FCSR.search(body), _PC.search(body), _STATUS.search(body)
    if len(regs) != 32 or len(fregs) != 32 or not (fcsr and pc and status):
        return None
    counters = {"cycles": int(status.group(2))}
    counters.update((name, int(value)) for name, value in _COUNTER.findall(body))
    detail = _DETAIL.search(body)
    return Dump(
        regs=[regs[i] for i in range(32)],
        fregs=[fregs[i] for i in range(32)],
        fcsr=int(fcsr.group(1), 16),
        pc=int(pc.group(1), 16),
        status=status.group(1),
        counters=counters,
        detail=detail.group(1) if detail else None,
        output=head.partition("\n")[2],  # after the "assembled ..." line
    )


def run(
    program: Path | str, options: list[str] | tuple[str, ...] = (), exe: Path | str = RVSIM
) -> Run:
    """Runs `exe program --batch options` the way the evaluator does: no
    input, and a time limit."""
    options = list(options)
    try:
        p = subprocess.run(
            [str(exe), str(program), "--batch", *options],
            stdin=subprocess.DEVNULL,
            capture_output=True,
            timeout=RUN_TIMEOUT_S,
        )
    except subprocess.TimeoutExpired:
        return Run(options, None)
    stdout = p.stdout.decode(errors="replace")
    return Run(options, p.returncode, stdout, p.stderr.decode(errors="replace"), parse_dump(stdout))


def pipeline_options(hazard: str, predictor: str) -> list[str]:
    return ["--hazard", hazard, "--predictor", predictor]


def configurations(hazards: tuple[str, ...] = HAZARDS) -> list[tuple[str, list[str]]]:
    """(name, options) of the single-cycle model and of every hazard unit x
    branch predictor combination of the pipeline."""
    found = [("single-cycle", ["--single-cycle"])]
    for hazard in hazards:
        for predictor in PREDICTORS:
            found.append((f"{hazard}/{predictor}", pipeline_options(hazard, predictor)))
    return found


def counter_problems(dump: Dump) -> list[str]:
    """Checks the relations that tie a pipeline run's counters together.

    Every redirect squashes exactly two wrong-path instructions, and a
    redirect is a mispredicted branch or a jalr. The cycles add up too:
    every retired instruction spends one cycle in WB, the first one gets
    there in cycle 5, every stall adds a cycle and every redirect two. A
    run that ends in a fault spends one more cycle, the faulting
    instruction's own in WB, where it is raised instead of retiring. (At
    the cycle limit there is no such sum: the run stops mid-flight.)
    """
    c = dump.counters
    if "retired" not in c:
        return []
    problems = []
    if c["squashed"] != 2 * c["redirects"]:
        problems.append(f"squashed = {c['squashed']}, but 2 x redirects = {2 * c['redirects']}")
    if not c["mispredicts"] <= c["redirects"] <= c["mispredicts"] + c["jalr"]:
        problems.append(
            f"redirects = {c['redirects']} is not between mispredicts = {c['mispredicts']}"
            f" and mispredicts + jalr = {c['mispredicts'] + c['jalr']}"
        )
    if c["mispredicts"] > c["branches"]:
        problems.append(f"mispredicts = {c['mispredicts']} > branches = {c['branches']}")
    if dump.status != "RUNNING":
        ends = 4 if dump.status == "ECALL_EXIT" else 5
        expected = c["retired"] + ends + c["stalls"] + 2 * c["redirects"]
        if c["cycles"] != expected:
            problems.append(
                f"cycles = {c['cycles']}, but retired + {ends} + stalls + 2 x redirects"
                f" = {expected}"
            )
    return problems
