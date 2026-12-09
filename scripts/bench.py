#!/usr/bin/env python3
"""Run-time benchmark under qemu-riscv64: minicc -O0 / -O1 vs GCC -O0 / -O2 on the same source.

Wall-clock time under user-mode QEMU tracks the number of executed guest
instructions closely, so it is a fair relative measure even without hardware.
"""
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tests"))
from run_tests import as_c  # noqa: E402

RV = ["riscv64-linux-gnu-gcc", "-march=rv64im", "-mabi=lp64"]
PROGRAMS = sys.argv[1:] or sorted(p.name for p in (ROOT / "benchmarks").glob("*.mc"))


def best_time(exe, runs=3):
    best = None
    for _ in range(runs):
        t = time.perf_counter()
        subprocess.run(["qemu-riscv64", exe], stdout=subprocess.DEVNULL, check=False)
        dt = time.perf_counter() - t
        best = dt if best is None else min(best, dt)
    return best


with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    print("| program | minicc -O0 | minicc -O1 | gcc -O0 | gcc -O2 |")
    print("|---|---:|---:|---:|---:|")
    for name in PROGRAMS:
        src = ROOT / "benchmarks" / name
        row = []
        for opt in ("-O0", "-O1"):
            asm, exe = d / f"m{opt}.s", d / f"m{opt}"
            subprocess.run([str(ROOT / "minicc"), opt, str(src), "-o", str(asm)], check=True)
            subprocess.run(RV + ["-nostdlib", "-static", "-o", str(exe), str(asm), str(ROOT / "runtime/runtime.S")], check=True)
            row.append(best_time(exe))
        c = d / "x.c"
        c.write_text(as_c(src.read_text()))
        for opt in ("-O0", "-O2"):
            exe = d / f"g{opt}"
            # glibc's static startup is linked for rv64gc; the user code is what we compare
            subprocess.run(["riscv64-linux-gnu-gcc", opt, "-static", "-fwrapv", "-w", "-o", str(exe), str(c)], check=True)
            row.append(best_time(exe))
        base = row[0]
        print(f"| {name} | " + " | ".join(f"{t * 1000:.0f} ms ({base / t:.1f}x)" for t in row) + " |", flush=True)
