"""The expectations a test program records about itself, in comments.

    # @expect a0=55 t1=0x37 s2=-1          integer registers at the end (ABI or xN names)
    # @expect-freg fa0=1.5 ft1=0x7fc00000  FP registers: raw bits in hex, or a float literal
    # @expect-fflags 0x11                  the exception flags (fcsr bits 4..0) at the end
    # @expect-status MEM_FAULT             the final status (default ECALL_EXIT)
    # @expect-output "55"                  what the program prints (C escapes; lines concatenate)
    # @expect-counters forward/2bit cycles=85 stalls=6
    #                                      counters of the configurations whose name matches
    #                                      (hazard/predictor, or single-cycle; * is a wildcard:
    #                                      stall/*, */btfn, */*)
    # @args --max-cycles 200               extra simulator options for every run
    # @rars no                             RARS cannot run this program (check_rars.py skips it)

Registers, flags, status and output are checked in every model that
handles hazards: the single-cycle one and the pipeline with the stall and
the forward unit, under every branch predictor.
"""

from __future__ import annotations

import re
import shlex
import struct
from dataclasses import dataclass, field
from pathlib import Path

from simlib import COUNTERS, FP_ABI, INT_ABI

PROGRAMS_DIR = Path(__file__).resolve().parent / "programs"
CANONICAL_NAN = 0x7FC00000

_ANNOTATION = re.compile(r"#\s*@([a-z][a-z-]*)\b(.*)$")
_ESCAPES = {"n": "\n", "t": "\t", "\\": "\\", '"': '"'}


@dataclass
class Expectations:
    regs: dict[int, int] = field(default_factory=dict)  # register number -> value
    fregs: dict[int, int] = field(default_factory=dict)  # register number -> raw bits
    fflags: int | None = None
    status: str = "ECALL_EXIT"
    output: str | None = None  # None: not checked
    counters: dict[str, dict[str, int]] = field(default_factory=dict)  # name pattern -> counters
    args: list[str] = field(default_factory=list)
    rars: bool = True


def int_reg_index(name: str) -> int:
    """Number of an integer register given as xN, an ABI name or fp."""
    n = name.strip().lower()
    if n == "fp":
        return 8
    m = re.fullmatch(r"x(\d+)", n)
    if m and int(m.group(1)) < 32:
        return int(m.group(1))
    if n in INT_ABI:
        return INT_ABI.index(n)
    raise ValueError(f"not an integer register: {name!r}")


def fp_reg_index(name: str) -> int:
    """Number of an FP register given as fN or an ABI name."""
    n = name.strip().lower()
    m = re.fullmatch(r"f(\d+)", n)
    if m and int(m.group(1)) < 32:
        return int(m.group(1))
    if n in FP_ABI:
        return FP_ABI.index(n)
    raise ValueError(f"not a floating-point register: {name!r}")


def parse_int_value(text: str) -> int:
    """Decimal (possibly negative) or 0x hex, as an unsigned 32-bit value."""
    value = int(text.strip(), 0)
    if not -(2**31) <= value < 2**32:
        raise ValueError(f"value out of 32-bit range: {text!r}")
    return value & 0xFFFFFFFF


def parse_float_value(text: str) -> int:
    """Raw bits in hex, or a float literal (nan is the canonical NaN)."""
    t = text.strip().lower()
    if t.startswith("0x"):
        return int(t, 16) & 0xFFFFFFFF
    if t in ("nan", "+nan"):
        return CANONICAL_NAN
    return struct.unpack("<I", struct.pack("<f", float(t)))[0]


def parse_c_string(text: str) -> str:
    """Contents of a double-quoted string with the escapes \\n \\t \\\\ \\"."""
    t = text.strip()
    if len(t) < 2 or t[0] != '"' or t[-1] != '"':
        raise ValueError(f"expected a double-quoted string, got {text!r}")
    out, body, i = [], t[1:-1], 0
    while i < len(body):
        if body[i] == "\\":
            if i + 1 >= len(body) or body[i + 1] not in _ESCAPES:
                raise ValueError(f"bad escape in {text!r}")
            out.append(_ESCAPES[body[i + 1]])
            i += 2
        else:
            out.append(body[i])
            i += 1
    return "".join(out)


def _pairs(text: str) -> list[tuple[str, str]]:
    pairs = []
    for item in text.split():
        name, eq, value = item.partition("=")
        if not eq or not name or not value:
            raise ValueError(f"expected name=value, got {item!r}")
        pairs.append((name, value))
    return pairs


def parse_annotations(path: Path | str) -> Expectations:
    """Reads the annotations of one program. Raises ValueError (with
    file:line) on a malformed one."""
    exp = Expectations()
    for lineno, line in enumerate(Path(path).read_text(encoding="utf-8").splitlines(), 1):
        m = _ANNOTATION.search(line)
        if not m:
            continue
        tag, rest = m.group(1), m.group(2).strip()
        try:
            if tag == "expect":
                for name, value in _pairs(rest):
                    exp.regs[int_reg_index(name)] = parse_int_value(value)
            elif tag == "expect-freg":
                for name, value in _pairs(rest):
                    exp.fregs[fp_reg_index(name)] = parse_float_value(value)
            elif tag == "expect-fflags":
                exp.fflags = int(rest, 0) & 0x1F
            elif tag == "expect-status":
                exp.status = rest.split()[0]
            elif tag == "expect-output":
                exp.output = (exp.output or "") + parse_c_string(rest)
            elif tag == "expect-counters":
                config, _, counters = rest.partition(" ")
                wanted = exp.counters.setdefault(config, {})
                for name, value in _pairs(counters):
                    if name not in COUNTERS:
                        raise ValueError(f"not a counter: {name!r}")
                    wanted[name] = int(value, 0)
            elif tag == "args":
                exp.args += shlex.split(rest)
            elif tag == "rars":
                if rest.lower() not in ("yes", "no"):
                    raise ValueError("@rars takes yes or no")
                exp.rars = rest.lower() == "yes"
            else:
                raise ValueError(f"unknown annotation @{tag}")
        except ValueError as e:
            raise ValueError(f"{path}:{lineno}: {e}") from None
    return exp


def collect_programs(targets: list[str]) -> list[Path]:
    """Every .s file named in targets (files or directories), sorted;
    without targets, everything under tests/programs/."""
    files: list[Path] = []
    for t in map(Path, targets or [PROGRAMS_DIR]):
        if t.is_dir():
            files += sorted(t.rglob("*.s"))
        elif t.is_file():
            files.append(t)
        else:
            raise FileNotFoundError(f"no such file or directory: {t}")
    return files
