#!/usr/bin/env python3
"""Static instruction counts for each example: minicc -O0 vs -O1 vs GCC -O0 (same source)."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
from run_tests import as_c  # noqa: E402

INSN = re.compile(r"^\s+[a-z][a-z0-9.]*(\s|$)")


def count(asm: str) -> int:
    n = 0
    for line in asm.splitlines():
        line = line.split("#")[0]
        if INSN.match(line) and not line.strip().startswith("."):
            n += 1
    return n


def minicc(src, opt):
    return count(subprocess.run([str(ROOT / "minicc"), opt, str(src)], capture_output=True, text=True, check=True).stdout)


def gcc(src):
    with tempfile.TemporaryDirectory() as d:
        c = Path(d) / "x.c"
        # only user code: drop the prelude's printf wrappers from the count by declaring them extern
        c.write_text("void print_int(int);void print_char(int);void print_str(const char*);\n" +
                     as_c(src.read_text()).split("\n", 4)[4])
        out = subprocess.run(["riscv64-linux-gnu-gcc", "-O0", "-march=rv64im", "-mabi=lp64", "-S", "-o", "-", str(c)],
                             capture_output=True, text=True, check=True).stdout
        return count(out)


print("| program | minicc -O0 | minicc -O1 | reduction | gcc -O0 |")
print("|---|---:|---:|---:|---:|")
for src in sorted((ROOT / "examples").glob("*.mc")):
    o0, o1, g = minicc(src, "-O0"), minicc(src, "-O1"), gcc(src)
    print(f"| {src.name} | {o0} | {o1} | {100 * (o0 - o1) / o0:.0f}% | {g} |")
