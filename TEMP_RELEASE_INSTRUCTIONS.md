# Veldanava Temporary Build Notes

> **Lưu ý:** ghi chú tạm, có thể còn cú pháp cũ. Cú pháp hiện tại: [README.md](README.md).

This archive is a temporary snapshot of the current experimental Veldanava compiler state.

## Contents

- `build/` pre-built artifacts from this repo snapshot
- `./build/veldanc` executable
- Source, tests, and docs for reference

## Current status

Veldanava can build and run small programs, but it is not a complete compiler yet.

Known limitations:

- `Sanction` enforces operators, built-in functions, user functions, classes, struct, variable kinds, visibility, types, and `Initialize_Heaven`. Real backend policy can still be expanded.
- `Incorporate` has minimal module tracking; known math functions require `Incorporate math;`.
- `ownership::init()` is currently a no-op.
- Class/struct support is incomplete.
- Legacy tests have been migrated to current syntax.

## Build

```bash
cmake -B build -S .
cmake --build build -j 4 --target veldanc
```

## Run smoke test

From the extracted folder:

```bash
./build/veldanc tests/positive/hello.veldanava
```

Expected output:

```text
42
[OK] Executed tests/positive/hello.veldanava
```

## Current sanctioned syntax

A complete program (verified with `build/veldanc`):

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    deliverance;
;

Sanction:
    revelation();
    unification;
    Sanc_invoke add();
    Omniversal_Providence;
    Existential_Archetype;
    establish;
;

Omniversal_Providence invoke add(a: origin_integer32, b: origin_integer32) -> origin_integer32:
    deliverance a + b;
;

Omniversal_Providence invoke main():
    establish origin_integer32 x = add(40, 2);
    revelation(x);
;
```

Rules (see [docs/KEYWORDS.md](docs/KEYWORDS.md) and [docs/LANGUAGE_RULES.md](docs/LANGUAGE_RULES.md)):

- Every keyword used must be declared in `Genesis:`. The only exception is `@star_king`, which needs `#Pre_Descent Primordial_Regalia`.
- Every builtin function, operator, variable kind, visibility, and type must be licensed in `Sanction:`. Your own functions use `Sanc_invoke name();`, and built-in functions use `name();`.
- Declarations (functions, classes, struct members) need a visibility keyword right before them: `Omniversal_Providence`, `Celestial_Innheritance`, or `Genesis_Imperium`.

Sectioned sanction syntax is intentionally rejected (this example is not valid code):

```text
Sanction:
    operators:
        plus;
    funcs:
        myfunc();
    oop:
        myclass();
;
```
