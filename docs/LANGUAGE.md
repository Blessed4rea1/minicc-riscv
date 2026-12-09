# The MiniC language

MiniC is a strict subset of C: every valid MiniC program is also a valid C program
(given prototypes for functions used before their definition), which is what makes
differential testing against GCC possible.

## Types

| Type | Meaning |
|---|---|
| `int` | 32-bit signed integer, two's-complement wrap-around on overflow |
| `int name[N]` | fixed-size array of `int` (local or global) |
| `int name[]` | array parameter (passed by reference, like C) |
| `void` | function return type only |

## Declarations

```c
int counter = 10;          // globals: constant initializer (folded at compile time) or zero
int table[64];             // global arrays are zero-initialized
int seed = (1 << 16) - 1;  // any constant expression

int f(int a, int b[]) {    // up to 8 parameters
    int x = a, y, z = 3;   // several declarators per line
    int buf[16];           // local arrays are uninitialized, as in C
    ...
}
```

Functions may be called before they are defined. Block scoping and shadowing follow C.

## Statements

`if` / `else`, `while`, `for` (with a declaration in the init clause), `break`, `continue`,
`return`, blocks, expression statements and the empty statement.

## Expressions (highest to lowest precedence)

| Operators | Associativity |
|---|---|
| `a[i]`  `f(x)`  `x++`  `x--` | left |
| `-x`  `+x`  `!x`  `~x`  `++x`  `--x` | right |
| `*`  `/`  `%` | left |
| `+`  `-` | left |
| `<<`  `>>` | left |
| `<`  `<=`  `>`  `>=` | left |
| `==`  `!=` | left |
| `&` | left |
| `^` | left |
| `|` | left |
| `&&` (short-circuit) | left |
| `||` (short-circuit) | left |
| `c ? a : b` | right |
| `=`  `+=`  `-=`  `*=`  `/=`  `%=`  `&=`  `|=`  `^=`  `<<=`  `>>=` | right |

Literals: decimal and hex integers, character literals (`'a'`, `'\n'`, `'\''`) and
string literals (only as the argument of `print_str`).
Escapes: `\n \t \r \0 \\ \' \"`. Comments: `//` and `/* */`.

## Built-in functions

| Function | Effect |
|---|---|
| `print_int(int x)` | print `x` in decimal |
| `print_char(int c)` | print one byte |
| `print_str("...")` | print a string literal |

The value returned by `main` becomes the process exit status.

## Semantics notes

* Integer arithmetic uses the RV64 `*W` instructions, so overflow wraps exactly like
  C compiled with `-fwrapv`. Shift amounts are taken modulo 32 (as the hardware does).
* Division rounds toward zero; `INT_MIN / -1` gives `INT_MIN` and dividing by zero gives
  `-1` (RISC-V defines both; neither traps). A constant division by zero is a compile error.
* Array accesses are not bounds-checked at run time, but constant out-of-range indices
  into fixed-size arrays are rejected at compile time.

## Compile-time errors

The compiler reports the first error with file, line, column and a caret, e.g.

```
prog.mc:4:17: error: function 'add' expects 2 arguments but 1 was given
    4 |     int total = add(1);
      |                 ^
```

Checked: undeclared/redeclared names, argument count and kind (array vs int), void
values used as ints, assignment to arrays or non-lvalues, `break`/`continue` outside
loops, missing or extra return values, non-constant global initializers, constant
division by zero, constant out-of-bounds indexing, oversized literals, and a missing or
ill-typed `main`. See [`tests/errors/`](../tests/errors) for one test per diagnostic.
