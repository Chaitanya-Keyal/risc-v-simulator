"""Test-program annotations, shared by run_tests.py and check_rars.py.

Every program under tests/programs/ records its expected final state in
comment annotations (see tests/programs/README.md for the full list):

    # @expect a0=55 t1=0x37 s2=-1          integer registers (ABI or xN names)
    # @expect-freg fa0=1.5 ft1=0x7fc00000  FP registers: hex bits or a float literal
    # @expect-fflags 0x10                  fcsr bits 4:0 at the end
    # @expect-status ECALL_EXIT            ILLEGAL_INSTRUCTION, MEM_FAULT, HALTED, ...
    # @expect-output "55\\n"               program stdout (C escapes, lines concatenate)
    # @expect-error "too large"            assembly fails, with this in the message
    # @stdin "42\\n"                       program stdin (C escapes, lines concatenate)
    # @expect-mem 0x40=0x12345678          word at an absolute address in our layout
    # @rars yes|no                         does the program run identically in RARS?
    # @args --max-cycles 200               extra simulator arguments
    # @varies t4 t5                        registers that may differ between models
"""

import re
import shlex
import struct
from pathlib import Path

TESTS_DIR = Path(__file__).resolve().parent
PROGRAMS_DIR = TESTS_DIR / "programs"
CANONICAL_NAN = 0x7FC00000
NUM_REGS = 32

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

ANNOTATION = re.compile(r"#\s*@([a-z][a-z-]*)\b(.*)$")
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", "\\": "\\", '"': '"', "'": "'"}


def int_reg_index(name: str) -> int:
    """Index 0..31 of an integer register given as xN, an ABI name or fp."""
    n = name.strip().lower()
    if n == "fp":
        return 8
    m = re.fullmatch(r"x(\d+)", n)
    if m and int(m.group(1)) < NUM_REGS:
        return int(m.group(1))
    if n in INT_ABI:
        return INT_ABI.index(n)
    raise ValueError(f"not an integer register: {name!r}")


def fp_reg_index(name: str) -> int:
    """Index 0..31 of an FP register given as fN or an FP ABI name."""
    n = name.strip().lower()
    m = re.fullmatch(r"f(\d+)", n)
    if m and int(m.group(1)) < NUM_REGS:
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


def float_bits(value: float) -> int:
    """IEEE-754 single-precision bit pattern of a Python float."""
    return struct.unpack("<I", struct.pack("<f", value))[0]


def parse_float_value(text: str) -> int:
    """0x hex bits, or a float literal (nan means the canonical NaN)."""
    t = text.strip().lower()
    if t.startswith(("0x", "-0x")):
        return int(t, 16) & 0xFFFFFFFF
    if t in ("nan", "+nan"):
        return CANONICAL_NAN
    return float_bits(float(t))


def parse_c_string(text: str) -> str:
    """Contents of a double-quoted string literal with C escapes."""
    t = text.strip()
    if len(t) < len('""') or t[0] != '"' or t[-1] != '"':
        raise ValueError(f"expected a double-quoted string, got {text!r}")
    body, out, i = t[1:-1], [], 0
    while i < len(body):
        c = body[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        if i + 1 >= len(body):
            raise ValueError(f"dangling backslash in {text!r}")
        e = body[i + 1]
        if e == "x":
            out.append(chr(int(body[i + 2 : i + 4], 16)))
            i += 4
        elif e in ESCAPES:
            out.append(ESCAPES[e])
            i += 2
        else:
            raise ValueError(f"unknown escape \\{e} in {text!r}")
    return "".join(out)


def parse_annotations(path) -> dict:
    """Read the @annotations of one test program.

    Returns a dict with:
      regs    {index: value}  expected integer registers (unsigned 32-bit)
      fregs   {index: bits}   expected FP registers (raw IEEE-754 bits)
      fflags  int | None      expected fcsr.fflags
      status  str             expected final status (default ECALL_EXIT)
      output  str | None      expected program output (None: not checked)
      error   str | None      the assembler must reject the program with a
                              message containing this (status ASSEMBLY_ERROR)
      stdin   str | None      input fed to the program (None: no input at all)
      mem     {addr: word}    expected memory words (our layout)
      rars    bool            runs identically in RARS
      args    [str]           extra simulator arguments
      varies  {index}         integer registers allowed to differ between models
    Raises ValueError (with file:line) on a malformed annotation.
    """
    ann = {
        "regs": {},
        "fregs": {},
        "fflags": None,
        "status": "ECALL_EXIT",
        "output": None,
        "error": None,
        "stdin": None,
        "mem": {},
        "rars": True,
        "args": [],
        "varies": set(),
    }
    lines = Path(path).read_text(encoding="utf-8").splitlines()
    for lineno, line in enumerate(lines, 1):
        m = ANNOTATION.search(line)
        if not m:
            continue
        tag, rest = m.group(1), m.group(2).strip()
        try:
            if tag == "expect":
                for item in rest.split():
                    name, _, value = item.partition("=")
                    ann["regs"][int_reg_index(name)] = parse_int_value(value)
            elif tag == "expect-freg":
                for item in rest.split():
                    name, _, value = item.partition("=")
                    ann["fregs"][fp_reg_index(name)] = parse_float_value(value)
            elif tag == "expect-fflags":
                ann["fflags"] = int(rest, 0) & 0x1F
            elif tag == "expect-status":
                ann["status"] = rest.split()[0]
            elif tag == "expect-output":
                ann["output"] = (ann["output"] or "") + parse_c_string(rest)
            elif tag == "expect-error":
                ann["error"] = parse_c_string(rest)
                ann["status"] = "ASSEMBLY_ERROR"
            elif tag == "stdin":
                ann["stdin"] = (ann["stdin"] or "") + parse_c_string(rest)
            elif tag == "expect-mem":
                for item in rest.split():
                    addr, _, value = item.partition("=")
                    ann["mem"][int(addr, 0)] = parse_int_value(value)
            elif tag == "rars":
                if rest.lower() not in ("yes", "no"):
                    raise ValueError("@rars takes yes or no")
                ann["rars"] = rest.lower() == "yes"
            elif tag == "args":
                ann["args"] += shlex.split(rest)
            elif tag == "varies":
                ann["varies"] |= {int_reg_index(name) for name in rest.split()}
            else:
                raise ValueError(f"unknown annotation @{tag}")
        except ValueError as e:
            raise ValueError(f"{path}:{lineno}: {e}") from None
    return ann


def collect_programs(targets) -> list:
    """Every .s file named in targets (files or directories), sorted."""
    if not targets:
        targets = [PROGRAMS_DIR]
    files = []
    for t in map(Path, targets):
        if t.is_dir():
            files += sorted(t.rglob("*.s"))
        elif t.is_file():
            files.append(t)
        else:
            raise FileNotFoundError(f"no such file or directory: {t}")
    return files
