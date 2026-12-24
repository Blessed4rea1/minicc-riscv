# minicc: a MiniC → RISC-V compiler, written from scratch in C

[![ci](https://github.com/Blessed4rea1/minicc-riscv/actions/workflows/ci.yml/badge.svg)](https://github.com/Blessed4rea1/minicc-riscv/actions/workflows/ci.yml)
![language](https://img.shields.io/badge/C11-no%20dependencies-blue)
![target](https://img.shields.io/badge/target-RISC--V%20RV64IM-orange)

`minicc` compiles **MiniC**, a subset of C with functions, recursion, arrays, globals,
loops and the full set of C integer operators, into **RISC-V RV64IM assembly**. Programs
are assembled with the GNU toolchain, linked with a small hand-written runtime (no libc)
and run on Linux/RISC-V, or under QEMU on any x86 machine.

It is about 2,500 lines of C11 with no dependencies: a hand-written lexer, a recursive-descent
parser, a semantic analyser with clang-style diagnostics, an AST optimiser, a register
allocator and a code generator. Correctness is checked by **differential testing against GCC** and a
**Csmith-style random program fuzzer**.

```
$ cat examples/nqueens.mc                      $ ./scripts/mcrun examples/nqueens.mc
int solutions;                                 1 queens: 1
                                               2 queens: 0
void place(int n, int row, int cols,           3 queens: 0
           int diag1, int diag2) {             4 queens: 2
    if (row == n) { solutions++; return; }     5 queens: 10
    int free = ~(cols | diag1 | diag2)         6 queens: 4
               & ((1 << n) - 1);               7 queens: 40
    while (free) {                             8 queens: 92
        int bit = free & -free;                9 queens: 352
        free ^= bit;
        place(n, row + 1, cols | bit,
              (diag1 | bit) << 1, (diag2 | bit) >> 1);
    }
}
```

## Highlights

- **A complete compiler pipeline in plain C11.** Lexer, recursive-descent parser, AST,
  scoped symbol tables, type checking, constant folding and RISC-V code generation. It
  builds warning-free with `-Wall -Wextra -Wpedantic -Werror` on GCC and Clang.
- **Real RISC-V output.** It follows the LP64 calling convention (arguments in `a0`–`a7`,
  16-byte stack alignment at calls, `s0` frame pointer). It uses `*W` instructions for
  exact 32-bit `int` semantics and handles frames larger than 12-bit immediates.
- **Register allocation.** Scalar locals, parameters and array pointers are ranked by a
  loop-weighted use count. The 11 heaviest live in the callee-saved registers `s1`–`s11`, so
  they survive calls without spilling, and the prologue saves only the registers it uses.
- **Optimisations you can measure.** `-O1` folds constants, simplifies algebra (`x*1`,
  `x+0`, `0 && …`) and removes dead branches. It strength-reduces `x * 2^k`, `x / 2^k` and
  `x % 2^k` (with correct rounding for negative numbers), and uses immediate-form
  instructions. It fuses comparisons into compare-and-branch (`bge s3, s5, .L5`) and writes
  results straight into their destination register. Compared with `-O0`, the generated
  code is **33–52 % smaller** and runs **1.1–3.8× faster**. On most benchmarks it is as fast
  as or faster than **GCC -O0** (tables below).
- **Good diagnostics.** Every error shows file:line:col with the source line and a caret.
  There are 28 negative tests, one per diagnostic.
- **Tested hard.** There are four layers of tests, described below. All of them run in CI
  on every push.

## Architecture

```mermaid
flowchart LR
    A[source .mc] --> B[lexer.c<br/>tokens]
    B --> C[parser.c<br/>recursive descent → AST]
    C --> D[sema.c<br/>scopes, types,<br/>frame layout]
    D --> E[fold.c<br/>constant folding,<br/>dead branches]
    E --> R[regalloc.c<br/>locals → s1..s11]
    R --> F[codegen.c<br/>RV64IM assembly]
    F --> G[riscv64 as/ld<br/>+ runtime.S]
    G --> H[ELF binary<br/>runs in QEMU / on RISC-V]
```

| File | Role |
|---|---|
| [`src/lexer.c`](src/lexer.c) | Tokens, maximal-munch punctuators, char/string escapes, hex literals, comments |
| [`src/parser.c`](src/parser.c) | Recursive-descent parser for the full grammar (in the file header), 13 precedence levels |
| [`src/sema.c`](src/sema.c) | Lexical scopes and shadowing, type checking (int / array / void), call checking, stack-slot allocation |
| [`src/fold.c`](src/fold.c) | Constant folding with RV64 semantics, algebraic identities, dead-branch elimination |
| [`src/regalloc.c`](src/regalloc.c) | Loop-weighted priority register allocation onto `s1`–`s11`, stack-frame re-packing |
| [`src/codegen.c`](src/codegen.c) | Code generation: register operands, destination-driven evaluation, branch fusion, strength reduction, prologue/epilogue |
| [`runtime/runtime.S`](runtime/runtime.S) | `_start`, buffered `print_int` / `print_char` / `print_str` via Linux syscalls, no libc |
| [`docs/LANGUAGE.md`](docs/LANGUAGE.md) | Language reference |

### Code generation strategy

MiniC has no address-of operator, so a scalar variable can never be aliased. That makes
every scalar local or parameter a safe candidate for a register. `regalloc.c` counts each
variable's uses, weighting a use inside *k* nested loops by 8^k. It then gives the
callee-saved registers `s1`–`s11` to the heaviest variables. Because these registers
survive calls, no save/restore code is needed around call sites. Variables that don't get
a register, arrays and globals stay in memory, and the stack frame is re-packed so
register variables take no stack space.

Ints are 32-bit but kept **sign-extended in 64-bit registers**. That means
`addw`/`mulw`/`divw`/`sllw` give exactly C's `int` behaviour, while `slt` and branches can
compare whole registers. Expressions are evaluated with operands taken straight from their
home registers. Results go directly into their destination (`t = a + b` becomes one
`addw s4, s2, s1`), and temporaries touch the stack only when both sides of an operator
are complex. `minicc` tracks stack depth so `sp` stays 16-byte aligned at every call, as
the psABI requires.

```c
int fib_iter(int n) {                  f_fib_iter:                  # n=s5, a=s2, b=s1, i=s3, t=s4
    int a = 0, b = 1;                      ...                       (prologue: save s1-s5)
    for (int i = 0; i < n; i++) {          li    s2, 0
        int t = a + b;                     li    s1, 1
        a = b;                             li    s3, 0
        b = t;                         .L3: bge   s3, s5, .L5          # fused compare-and-branch
    }                                      addw  s4, s2, s1             # result written to its home
    return a;                              mv    s2, s1
}                                          mv    s1, s4
                                           addiw s3, s3, 1              # i++ in place
                                           j     .L3
                                       .L5: mv    a0, s2
```

Each iteration runs 6 instructions with no memory traffic. At `-O0` the same loop runs
39 instructions, 19 of them loads or stores.

## Optimisation results

**Code size.** Static instruction counts for the bundled examples
(`python3 scripts/codesize.py`). `-O0` is the naive stack-machine code generator; `-O1` is
the default. GCC at `-O0` on the same source is shown for reference.

| program | minicc -O0 | minicc -O1 | reduction | gcc -O0 |
|---|---:|---:|---:|---:|
| collatz.mc | 143 | 77 | 46% | 90 |
| fib.mc | 149 | 93 | 38% | 109 |
| hanoi.mc | 208 | 109 | 48% | 117 |
| hello.mc | 36 | 24 | 33% | 23 |
| matmul.mc | 344 | 164 | 52% | 217 |
| nqueens.mc | 213 | 115 | 46% | 130 |
| quicksort.mc | 413 | 247 | 40% | 297 |
| sieve.mc | 120 | 68 | 43% | 87 |

**Run time.** These are the programs in [`benchmarks/`](benchmarks), run under
`qemu-riscv64` (`python3 scripts/bench.py`). Each figure is the best of 3 runs, and the
speed-up is relative to minicc `-O0`. User-mode QEMU timing roughly tracks the number of
executed instructions, but expect ±15 % noise between runs.

| program | minicc -O0 | minicc -O1 | gcc -O0 | gcc -O2 |
|---|---:|---:|---:|---:|
| collatz.mc | 1248 ms (1.0x) | 472 ms (2.6x) | 526 ms (2.4x) | 496 ms (2.5x) |
| fib.mc | 94 ms (1.0x) | 87 ms (1.1x) | 95 ms (1.0x) | 26 ms (3.6x) |
| matmul.mc | 389 ms (1.0x) | 102 ms (3.8x) | 152 ms (2.6x) | 46 ms (8.4x) |
| nqueens.mc | 37 ms (1.0x) | 21 ms (1.7x) | 36 ms (1.0x) | 25 ms (1.5x) |
| sieve.mc | 497 ms (1.0x) | 331 ms (1.5x) | 310 ms (1.6x) | 180 ms (2.8x) |

minicc `-O1` matches or beats GCC `-O0` everywhere except `sieve` (about the same, within
noise). GCC `-O2` stays ahead on call-heavy and array-heavy code. Its main advantages are
inlining (`fib`), loop-invariant code motion and strength-reducing array indexing
(`matmul`): obvious next steps for this compiler.

## Testing

| Layer | What it checks |
|---|---|
| **Differential tests** ([`tests/run_tests.py`](tests/run_tests.py)) | Every program in `tests/programs/`, `examples/` and `benchmarks/` is compiled by minicc (run under `qemu-riscv64`) **and** by the host C compiler. stdout and exit status must match exactly, at both `-O0` and `-O1`. |
| **Diagnostic tests** ([`tests/errors/`](tests/errors)) | 28 invalid programs, each with an `// expect-error:` header. The compiler must reject each one cleanly with that message. |
| **Differential fuzzing** ([`tests/fuzz.py`](tests/fuzz.py)) | Csmith-style generator of random, UB-free programs: nested loops, `break`/`continue`, arrays, helper functions, every operator, wrap-around arithmetic, and more live variables than there are registers. Compared against GCC at both optimisation levels. 8,000+ programs pass locally, and 500 new ones run in CI on every push. |
| **Sanitizers** (`make sanitize`) | The compiler itself is built with AddressSanitizer + UBSan and runs the whole suite. |

The fuzzer found a real-world corner case during development: GCC may rewrite `-(x / d)` as
`x / -d`, which traps on x86 for `x = INT_MIN`. The generator therefore keeps dividends odd,
so the reference side never hits undefined behaviour.

## Quick start

```bash
# Ubuntu / Debian (or WSL)
sudo apt-get install -y build-essential gcc-riscv64-linux-gnu qemu-user python3

make                                  # build ./minicc
./scripts/mcrun examples/fib.mc       # compile, link with the runtime, run under QEMU
make test                             # full differential + diagnostic suite
make fuzz                             # 300 random programs vs GCC
make sanitize                         # suite with ASan + UBSan
```

Compiler options:

```
minicc [options] <file.mc>
  -o <file>     write assembly to <file> (default: stdout)
  -O0           naive code: no constant folding, no peephole code generation
  -O1           optimize (default)
  --tokens      print the token stream and exit
  --ast         print the checked (and folded) AST and exit
  --stats       print compilation statistics to stderr
```

Manual pipeline:

```bash
./minicc examples/sieve.mc -o sieve.s
riscv64-linux-gnu-gcc -march=rv64im -mabi=lp64 -nostdlib -static -o sieve sieve.s runtime/runtime.S
qemu-riscv64 ./sieve
```

## Language at a glance

```c
int table[100];                 // global arrays, zero-initialised
int seed = (1 << 16) - 1;       // constant-folded global initialisers

void fill(int a[], int n) {     // array parameters, void functions
    for (int i = 0; i < n; i++) a[i] = i * i;
}

int main() {
    int local[10], total = 0;
    fill(local, 10);
    for (int i = 0; i < 10; i++) {
        if (i % 3 == 0) continue;
        total += local[i] > 20 ? local[i] : -local[i];
    }
    print_str("total = "); print_int(total); print_char('\n');
    return total & 255;         // exit status
}
```

The full reference is in [docs/LANGUAGE.md](docs/LANGUAGE.md).

## Roadmap

- [x] Register allocation for scalar locals, parameters and array pointers
- [ ] Keep expression temporaries in registers across calls (removes the remaining stack traffic)
- [ ] Loop-invariant code motion and induction-variable strength reduction for array indexing
- [ ] Inlining of small leaf functions
- [ ] Pointers and `char` type
- [ ] Emit RISC-V compressed (RVC) instructions
- [ ] RV32 target option

## Project layout

```
include/minicc.h     shared AST / token / type definitions
src/                 lexer, parser, sema, fold, codegen, AST dump, driver
runtime/runtime.S    program entry and I/O (no libc)
examples/            showcase programs (also part of the test suite)
benchmarks/          heavier run-time benchmarks (also checked against GCC)
tests/               differential test runner, fuzzer, positive and negative tests
scripts/             mcrun (compile+run), codesize (code-size table), bench (run-time table)
docs/LANGUAGE.md     language reference
```

## License

MIT © Abdiqafar Mohamoud
