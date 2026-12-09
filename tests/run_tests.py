#!/usr/bin/env python3
"""
minicc test suite.

1. Differential tests: every program in tests/programs/ and examples/ is
   compiled twice -- by minicc (run on RISC-V under QEMU) and by the host C
   compiler (MiniC is a subset of C). stdout and exit status must match, at
   both -O0 and the default optimisation level.
2. Diagnostic tests: every file in tests/errors/ must be rejected with the
   message given in its "// expect-error:" header.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MINICC = ROOT / "minicc"
RUNTIME = ROOT / "runtime" / "runtime.S"
RV_CC = os.environ.get("RV_CC", "riscv64-linux-gnu-gcc")
QEMU = os.environ.get("QEMU", "qemu-riscv64")
HOST_CC = os.environ.get("HOST_CC", "cc")

PRELUDE = """\
#include <stdio.h>
static void print_int(int x) { printf("%d", x); }
static void print_char(int c) { putchar(c); }
static void print_str(const char *s) { fputs(s, stdout); }
"""

FUNC_DEF = re.compile(r"^(int|void)\s+([A-Za-z_]\w*)\s*\(([^)]*)\)\s*\{", re.M)

GREEN, RED, DIM, RESET = ("\033[32m", "\033[31m", "\033[2m", "\033[0m") if sys.stdout.isatty() else ("",) * 4


def as_c(source: str) -> str:
    """MiniC lets functions be used before they are defined; C needs prototypes."""
    protos = "".join(f"{ret} {name}({params});\n" for ret, name, params in FUNC_DEF.findall(source)
                     if name != "main")
    return PRELUDE + protos + source


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, timeout=20, **kw)


def run_minicc(src: Path, tmp: Path, opt: str):
    asm, exe = tmp / f"{src.stem}{opt}.s", tmp / f"{src.stem}{opt}"
    r = run([str(MINICC), opt, str(src), "-o", str(asm)])
    if r.returncode:
        return None, f"minicc failed:\n{r.stderr}"
    r = run([RV_CC, "-march=rv64im", "-mabi=lp64", "-nostdlib", "-static", "-o", str(exe), str(asm), str(RUNTIME)])
    if r.returncode:
        return None, f"assembler/linker failed:\n{r.stderr}"
    r = run([QEMU, str(exe)])
    return (r.stdout, r.returncode), None


def run_reference(src: Path, tmp: Path):
    csrc, exe = tmp / f"{src.stem}.c", tmp / f"{src.stem}.ref"
    csrc.write_text(as_c(src.read_text()))
    r = run([HOST_CC, "-std=c11", "-O1", "-fwrapv", "-w", "-o", str(exe), str(csrc)])
    if r.returncode:
        return None, f"host compiler rejected program:\n{r.stderr}"
    r = run([str(exe)])
    return (r.stdout, r.returncode & 0xFF), None


def diff_test(src: Path, tmp: Path):
    ref, err = run_reference(src, tmp)
    if err:
        return err
    for opt in ("-O0", "-O1"):
        got, err = run_minicc(src, tmp, opt)
        if err:
            return f"[{opt}] {err}"
        if got != ref:
            return (f"[{opt}] output mismatch\n--- expected (exit {ref[1]})\n{ref[0]}"
                    f"--- got (exit {got[1]})\n{got[0]}")
    return None


def error_test(src: Path, tmp: Path):
    m = re.search(r"//\s*expect-error:\s*(.+)", src.read_text())
    if not m:
        return "missing '// expect-error:' header"
    want = m.group(1).strip()
    r = run([str(MINICC), str(src), "-o", str(tmp / "x.s")])
    if r.returncode == 0:
        return f"compiled successfully, expected error containing: {want}"
    if r.returncode != 1 or "error" not in r.stderr:
        return f"crashed or bad exit status {r.returncode}:\n{r.stderr}"
    if want not in r.stderr:
        return f"wrong diagnostic\n  expected: {want}\n  got:      {r.stderr.splitlines()[0]}"
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("filter", nargs="?", default="", help="only run tests whose name contains this")
    args = ap.parse_args()

    for tool in (RV_CC, QEMU, HOST_CC):
        if not shutil.which(tool):
            sys.exit(f"missing tool: {tool} (see README for setup)")
    if not MINICC.exists():
        sys.exit("build minicc first: make")

    suites = [
        ("run", diff_test, sorted((ROOT / "tests" / "programs").glob("*.mc")) + sorted((ROOT / "examples").glob("*.mc"))
         + sorted((ROOT / "benchmarks").glob("*.mc"))),
        ("error", error_test, sorted((ROOT / "tests" / "errors").glob("*.mc"))),
    ]
    passed = failed = 0
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        for kind, fn, files in suites:
            for f in files:
                if args.filter not in f.name:
                    continue
                err = fn(f, tmp)
                name = f"{kind:5} {f.relative_to(ROOT)}"
                if err:
                    failed += 1
                    print(f"{RED}FAIL{RESET} {name}\n{DIM}{err}{RESET}")
                else:
                    passed += 1
                    print(f"{GREEN}PASS{RESET} {name}")
    print(f"\n{passed} passed, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
