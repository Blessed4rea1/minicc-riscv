# minicc: a MiniC → RISC-V compiler, written from scratch in C

[![ci](https://github.com/Blessed4rea1/minicc-riscv/actions/workflows/ci.yml/badge.svg)](https://github.com/Blessed4rea1/minicc-riscv/actions/workflows/ci.yml)
![language](https://img.shields.io/badge/C11-no%20dependencies-blue)
![target](https://img.shields.io/badge/target-RISC--V%20RV64IM-orange)

`minicc` compiles **MiniC**, a subset of C with functions, recursion, arrays, globals,
loops and the full set of C integer operators, into **RISC-V RV64IM assembly**. Programs
are assembled with the GNU toolchain, linked with a small hand-written runtime (no libc)
and run on Linux/RISC-V, or under QEMU on any x86 machine.

It is about 2,300 lines of C11 with no dependencies: a hand-written lexer, a recursive-descent
parser, a semantic analyser with clang-style diagnostics, an AST optimiser and a code
generator. Correctness is checked by **differential testing against GCC** and a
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
- **Optimisations you can measure.** `-O1` folds constants and simplifies algebra (`x*1`,
  `x+0`, `0 && …`). It removes dead branches, turns `x * 2^k` into a shift, uses
  immediate-form instructions, and loads leaf operands straight into registers instead of
  going through the stack. Comparisons fuse into compare-and-branch (`bge a1, a0, .L3`).
  Together these cut the generated code by **14–40 %** (table below).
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
    E --> F[codegen.c<br/>RV64IM assembly]
    F --> G[riscv64 as/ld<br/>+ runtime.S]
    G --> H[ELF binary<br/>runs in QEMU / on RISC-V]
```

| File | Role |
|---|---|
| [`src/lexer.c`](src/lexer.c) | Tokens, maximal-munch punctuators, char/string escapes, hex literals, comments |
| [`src/parser.c`](src/parser.c) | Recursive-descent parser for the full grammar (in the file header), 13 precedence levels |
| [`src/sema.c`](src/sema.c) | Lexical scopes and shadowing, type checking (int / array / void), call checking, stack-slot allocation |
| [`src/fold.c`](src/fold.c) | Constant folding with RV64 semantics, algebraic identities, dead-branch elimination |
| [`src/codegen.c`](src/codegen.c) | Code generation, register-light expression evaluation, branch fusion, prologue/epilogue |
| [`runtime/runtime.S`](runtime/runtime.S) | `_start`, buffered `print_int` / `print_char` / `print_str` via Linux syscalls, no libc |
| [`docs/LANGUAGE.md`](docs/LANGUAGE.md) | Language reference |

### Code generation strategy

Expression results live in `a0`. Ints are 32-bit but kept **sign-extended in 64-bit
registers**. That means `addw`/`mulw`/`divw`/`sllw` give exactly C's `int` behaviour, while
`slt` and branches can compare whole registers. Intermediate values spill to the machine
stack only when needed. A leaf operand (a constant or scalar variable) goes straight into
`a1`, and a small constant becomes an immediate. `minicc` tracks stack depth so `sp` stays
16-byte aligned at every call, as the psABI requires.

```c
int fib(int n) {                           f_fib:  ...
    if (n < 2) return n;                       lw   a0, -24(s0)
    return fib(n - 1) + fib(n - 2);            mv   a1, a0
}                                              li   a0, 2
                                               bge  a1, a0, .L1        # fused compare-and-branch
                                               lw   a0, -24(s0)
                                               j    .L.return.fib
                                           .L1:
                                               lw   a0, -24(s0)
                                               addiw a0, a0, -1        # immediate form
                                               call f_fib
                                               ...
```

## Optimisation results

Static instruction counts for the bundled examples (`python3 scripts/codesize.py`). The
`-O0` column is the naive stack-machine code generator; `-O1` is the default. GCC at `-O0`
on the same source is shown for reference.

| program | minicc -O0 | minicc -O1 | reduction | gcc -O0 |
|---|---:|---:|---:|---:|
| collatz.mc | 147 | 88 | 40% | 90 |
| fib.mc | 155 | 110 | 29% | 109 |
| hanoi.mc | 210 | 180 | 14% | 117 |
| hello.mc | 38 | 25 | 34% | 23 |
| matmul.mc | 353 | 248 | 30% | 217 |
| nqueens.mc | 215 | 160 | 26% | 130 |
| quicksort.mc | 430 | 338 | 21% | 297 |
| sieve.mc | 125 | 95 | 24% | 87 |

At `-O1`, minicc's output is roughly the size of GCC's unoptimised output. The rest of the
gap is mostly argument passing through the stack, which a register allocator would fix
(see the roadmap).

## Testing

| Layer | What it checks |
|---|---|
| **Differential tests** ([`tests/run_tests.py`](tests/run_tests.py)) | Every program in `tests/programs/` and `examples/` is compiled by minicc (run under `qemu-riscv64`) **and** by the host C compiler. stdout and exit status must match exactly, at both `-O0` and `-O1`. |
| **Diagnostic tests** ([`tests/errors/`](tests/errors)) | 28 invalid programs, each with an `// expect-error:` header. The compiler must reject each one cleanly with that message. |
| **Differential fuzzing** ([`tests/fuzz.py`](tests/fuzz.py)) | Csmith-style generator of random, UB-free programs: nested loops, `break`/`continue`, arrays, helper functions, every operator, wrap-around arithmetic. Compared against GCC at both optimisation levels. 1,700+ programs pass locally, and 500 new ones run in CI on every push. |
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

- [ ] Linear-scan register allocation for locals and arguments (removes most stack traffic)
- [ ] Pointers and `char` type
- [ ] Emit RISC-V compressed (RVC) instructions
- [ ] RV32 target option

## Project layout

```
include/minicc.h     shared AST / token / type definitions
src/                 lexer, parser, sema, fold, codegen, AST dump, driver
runtime/runtime.S    program entry and I/O (no libc)
examples/            showcase programs (also part of the test suite)
tests/               differential test runner, fuzzer, positive and negative tests
scripts/             mcrun (compile+run), codesize (optimisation benchmark)
docs/LANGUAGE.md     language reference
```

## License

MIT © Anfal Mohamoud
