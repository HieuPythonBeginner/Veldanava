# Veldanava

A low-level / mid-level hybrid language for systems programming and scripting.

Current state: **experimental**. The compiler (`veldanc`) builds a native
x86-64 Linux executable (ELF). Native is the only backend; the virtual machine
has been removed. See [Known limitations](#known-limitations).

Keyword names are listed in [docs/KEYWORDS.md](docs/KEYWORDS.md).

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target veldanc
```

## Run

Compile to a native executable and run it:

```bash
./build/veldanc program.veldanava
```

To keep the executable instead:

```bash
./build/veldanc program.veldanava --native -o program
```

Pass program arguments after `--`:

```bash
./build/veldanc program.veldanava -- alpha beta
```

Build a native executable (x86-64 Linux, subset of the language):

```bash
./build/veldanc program.veldanava --native -o program
./program
```

## A first program

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    verdict;
    traverse;
    establish;
    invoke;
;
Incorporate math;

Sanction:
    domain_span();
    Sanc_invoke math<->max();
    establish;
    origin_integer32;
    Omniversal_Providence;
    unification;
    revelation();
;

Omniversal_Providence invoke main():
    establish origin_integer32 total = 0;
    traverse i belong domain_span(4):
        total = total + i;
    ;
    verdict total > 3:
        revelation(math<->max(total, 3));
    ;
    otherwise:
        revelation(0);
    ;
;
```

Output: `6`

Every file starts with the two header lines `#Pre_Descent Primordial_Regalia`
and `#Beginning_Eden`.

## Syntax overview

- **Keywords:** write them without a prefix, but every keyword a file uses must be
  declared in a `Genesis:` block (for example `verdict;`). Missing declarations are
  a compile error. The only exception is `@star_king` (sovereign mode), which
  exempts the file from `Genesis:`. Use it only when a feature needs it (for example
  `Initialize_Heaven`); the examples in this README declare `Genesis:` explicitly.
- **Functions:** `Omniversal_Providence invoke name(params) -> type:` ... `;`. Without `->`,
  the function returns nothing. The visibility keyword is required.
- **Variables:** `establish origin_integer32 x = 1;`
- **Output:** `revelation(expr);`
- **Branches:** `verdict cond:` ... `;`, then optional `nextlaw cond:`
  and `otherwise:` blocks. Every branch must end with `;`.
- **While loop:** `endure cond:` ... `;`
- **For loop:** `traverse i belong domain_span(n):` ... `;`
- **Exit code:** if `main` declares `-> origin_integer32`, its `deliverance`
  value becomes the process exit code (low 8 bits).

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Sanction:
    revelation();
    origin_integer32;
    Omniversal_Providence;
;

Genesis:
    deliverance;
    invoke;
;

Omniversal_Providence invoke main() -> origin_integer32:
    revelation(7);
    deliverance 7;
;
```

## Sanction

`Sanction:` lists the operators and functions a file may use. Each entry ends
with `;`.

*Complete file (compiles as is):*

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Sanction:
    unification;      // allows +
    revelation();     // allows the revelation(...) builtin
;
```

Using an operator or a non-built-in function without a matching entry is a
compile error.

Functions, classes and structs you write yourself must be listed too, with
`Sanc_invoke`, `Sanc_genus` and `Sanc_composaggregate`. Methods count as
functions, so a method needs `Sanc_invoke <name>();` as well. A method must take
`self` as its first parameter, for example `Omniversal_Providence invoke get(self: Box) -> origin_integer32:`.

*Complete file (compiles as is):*

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Sanction:
    Sanc_invoke helper();        // allows helper()
    Sanc_genus Box();            // allows the class Box
    Sanc_composaggregate Pt();   // allows the struct Pt
;
```

A declaration without its `Sanc_*` entry is a compile error at the declaration.
`main` does not need one. Functions and classes declared inside a `realm` are
licensed by their qualified name, for example `Sanc_invoke foo<->bar();` or
`Sanc_genus foo<->Box();`.

## Incorporate (modules)

`Incorporate` imports a module. Calls use the `module<->name` form.

*Complete file (compiles as is):*

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Incorporate math;                                   // every symbol
Incorporate math sanctioned_only abs, max, min;     // only the listed symbols
```

Symbols that are not listed under `sanctioned_only` cannot be called.

Standard modules in `modules/`:

- `math`: `abs`, `min`, `max`, `floor`, `ceil`, `sqrt`, `pow`, `sin`, `cos`, `tan`
- `revelation`: `receive_line`, `read_archive`, `inscribe_archive`, `inscribe_bytes`, `inscribe_heap`
- `chain`: `cardinality`, `rune_fusion`, `concordance`, `fragment`, `seek_rune`, `rune_at`, `rune_from`
- `origin_integer`: `to_inscription`

Call a module function with `<->`, for example `chain<->cardinality(s)`.

## Built-in functions

- `revelation(value)`: print a value
- `domain_span(n)`: the sequence `0 .. n-1` for `traverse`; `domain_span(lo, hi)`: `lo .. hi-1`
- `invocation_count()`: number of program arguments (after `--`)
- `invocation_arguments(i)`: program argument `i` as a string (empty string if out of range)

## Tests

```bash
export VELDANC=$PWD/build/veldanc
python3 tests/test_runner.py      # runtime tests (positive and negative), native backend
python3 tests/native_test.py      # native backend tests
python3 tests/ownership_test.py   # ownership / move checks
python3 tests/docs_examples_test.py # every Veldanava code example in the docs compiles and runs
```

A positive test may have companion files next to it:

- `name.expected`: expected stdout (lines starting with `[OK]` are ignored)
- `name.args`: program arguments, separated by spaces
- `name.exitcode`: expected exit code (default 0)

## Known limitations

- The native backend supports only part of the language. Known gaps:
  the `rune` type and unsigned literals (for example `origin_unsigned32 u = 7;`
  is rejected natively).
  The native compiler reports these with a clear error instead of producing
  wrong code.
- Program arguments (`invocation_count`, `invocation_arguments`) work in native
  executables. Pass them after `--` to `veldanc`, or on the command line of the
  executable.
- Veldora is frozen; it is not built by default.
- Self-hosting (compiling Veldanava with Veldanava) covers the native backend:
  `selfhost/native/bootstrap.sh` rebuilds the compiler with itself and reaches a fixed
  point (G1 == G2 == G3 byte-for-byte). It is not yet a full replacement for the C++
  compiler: the self-hosted driver has only the native path, it does not print
  error messages (only exit codes are compared), and the typechecker has no separate
  check. Details and measured numbers are in `selfhost/README.md`.
