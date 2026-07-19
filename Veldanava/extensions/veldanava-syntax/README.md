# Veldanava Language Support

Syntax highlighting for the Veldanava programming language in Visual Studio Code.

---

## The Star King Dragon's Gift

Named after **Veldanava** (ヴェルダナーヴァ), the Star King Dragon and Creator God of the Tensura universe who shaped reality itself through ultimate divine power. This extension brings the cosmic elegance of the True Dragon's language to your code editor.

> *"The being who created the Central World and countless other worlds, giving up omnipotence to become part of his own creation."*

---

## Features

- Syntax highlighting for `.veldanava` files
- Support for keywords: `genesis`, `Sanction`, `Incorporate`, `func`, `class`, `struct`, `let`, `const`, `if`, `else`, `elif`, `while`, `for`
- Support for type keywords: `i32`, `i64`, `u32`, `u64`, `f32`, `f64`, `bool`, `string`, `char`, `void`
- String literals, f-strings, integers and floats
- Comment toggling with `//`

---

## Installation (Local)

1. Download and install the extension manually:
   - Zip the `veldanava-syntax` folder
   - In VS Code: `Extensions` → `...` → `Install from VSIX`

---

## Publishing to VS Code Marketplace

```bash
npm install -g @vscode/vsce
vsce package
vsce publish
```

Requires a Personal Access Token from https://marketplace.visualstudio.com/manage.