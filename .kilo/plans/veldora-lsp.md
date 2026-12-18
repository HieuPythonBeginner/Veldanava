# Implement Veldora Language Server (LSP) + Semantic Tokens

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ, có thể dùng cú pháp cũ (đã có bảng đổi tên Veldanava). Tên từ khóa hiện tại: [KEYWORDS.md](../../docs/KEYWORDS.md).

## Context
Project Veldanava has 4 True Dragon languages. **Veldora** already has:
- A working compiler/interpreter at `Veldanava/Veldora/`
- A VS Code extension at `Veldora/extensions/veldora-language-support/` (syntax highlighting + theme only, **no LSP**)

The VS Code extension currently only provides:
- `package.json` with `contributes.languages` / `contributes.grammars` / `contributes.themes`
- TextMate grammar `syntaxes/veldora.tmLanguage.json`
- Theme `themes/veldora.json` with `semanticTokenColors` already defined but **inactive** (no LSP to produce semantic tokens)

Theme semantic token colors mapping (must be preserved):
```json
"semanticTokenColors": {
  "variable": "#B7F0FF",
  "parameter": "#FFD54F",
  "property": "#59F3FF",
  "variable.readOnly": "#9EDCFF",
  "property.readOnly": "#7AE8FF",
  "property.static": "#A970FF",
  "enumMember": "#FFB347",
  "property.declaration": "#8BE9FD",
  "variable.defaultLibrary": "#CBEEFF"
}
```

## Goal
Add a **real Language Server** for Veldora so that:
1. VS Code gets **semantic tokens** (not just TextMate) for `.veldora` files.
2. `semanticTokenColors` in the theme become **active**.
3. Variables, parameters, properties, readonly members, enums... are colored exactly per the Tempest spec.
4. The extension remains installable as a single `.vsix`.

## Constraints
- Keep the existing VS Code extension structure (`Veldora/extensions/veldora-language-support/`).
- Add a new `server/` folder inside the extension for the LSP server source.
- Language: **TypeScript** for the LSP server and VS Code client.
- Use `vscode-languageclient` / `vscode-languageserver` packages (standard approach).
- The existing Veldora grammar (`veldora.tmLanguage.json`) must remain untouched for backward compatibility.
- Semantic tokens are **in addition to** TextMate grammar. TextMate still handles comments, strings, keywords, numbers, operators, punctuation, identifiers. LSP handles semantic refinements on top.

## Deliverables
1. **LSP Server** (`server/server.ts`) that:
   - Parses `.veldora` source into an AST using Veldora's parser logic.
   - Walks the AST to assign semantic token types:
     - `variable` for general identifiers
     - `parameter` for function parameters
     - `property` for object members
     - `variable.readOnly` / `property.readOnly` for frozen/crystal members
     - `property.static` for shared/non-instance members
     - `enumMember` for symbolic constants
     - `property.declaration` for bound/initialized identifiers
     - `variable.defaultLibrary` for captured/outer-scope identifiers
   - Emits semantic tokens via LSP `textDocument/semanticTokens` with proper token types and modifiers.
   - Also supports basic LSP features: `textDocument/didOpen`, `textDocument/didChange`, `textDocument/hover` (optional), `textDocument/definition` (optional).

2. **VS Code Extension Client** (`src/extension.ts` or webpack bundle inside the existing extension) that:
   - Spawns the LSP server (`node server/server.js`).
   - Registers `SemanticTokensProvider` for `veldora` language.
   - Activates on `onLanguage:veldora`.
   - Keeps existing theme contribution (`themes/veldora.json`) unchanged.

3. **Build/Debug instructions** inside the extension README for running the LSP server.

4. **Updated `package.json`** for the extension:
   - Add `main: ./out/extension.js`
   - Add `activationEvents: ["onLanguage:veldora"]`
   - Add dependencies: `vscode-languageclient`, `vscode-languageserver`, `vscode-languageserver-textdocument`.
   - Add `scripts` for compiling TypeScript and watching.

## AST Reference (Veldora)
Reuse AST node types from `Veldanava/Veldora/src/frontend/ast/ast.h` (converted to TS):
- `ProgramNode`, `BlockNode`
- `VarDeclNode`, `AssignNode`, `BinaryExprNode`, `UnaryExprNode`
- `IdentifierNode`, `MemberExprNode`, `LiteralNode`, `ArrayLitNode`, `IndexExprNode`
- `IfStmtNode`, `WhileStmtNode`, `ForStmtNode`, `ReturnStmtNode`
- `FuncDefNode`, `FuncCallNode`
- Dragon-specific nodes (if needed for semantic context):
  - `FreezeDeclNode`, `ThawStmtNode`, `CrystalDeclNode`, `PreserveStmtNode`, `SuspendStmtNode`, `FixationStmtNode`, `StillBlockNode`, `FrostStmtNode`, `EternalBlockNode`, `AbsoluteDeclNode`

## Semantic Token Mapping Rules
| AST Context | LSP Semantic Token | Modifier |
|---|---|---|
| General variable / identifier | `variable` | — |
| Function parameter | `parameter` | — |
| Object member access | `property` | — |
| Frozen variable (`freeze`) | `variable` | `readOnly` |
| Frozen object member (`crystal` / `fixation`) | `property` | `readOnly` |
| Shared/static member | `property` | `static` |
| Enum / symbolic constant | `enumMember` | — |
| Initialized/bound identifier | `property` | `declaration` |
| Captured from outer scope | `variable` | `defaultLibrary` |

## Example
Given:
```veldora
freeze hp = 100
crystal Player { name level }
preserve cache
```
Expected semantic tokens:
- `freeze` → keyword (handled by TextMate)
- `hp` → `variable` + `readOnly`
- `100` → number (TextMate)
- `crystal` → keyword
- `Player` → `property` + `declaration`
- `name` → `property` + `readOnly`
- `level` → `property` + `readOnly`
- `preserve` → keyword
- `cache` → `variable` + `defaultLibrary`

## Verification
After implementation:
1. Build the extension: `cd Veldora/extensions/veldora-language-support && npm install && npm run compile && vsce package`
2. Install the VSIX in VS Code.
3. Open `tests/test_veldora_lang.veldora`.
4. Run "Developer: Inspect Semantic Tokens" on identifiers.
5. Verify colors match the Tempest spec.

## Notes
- Do NOT change existing TextMate grammar unless necessary.
- Do NOT modify theme `semanticTokenColors` — it is already correct.
- If parsing logic from the C++ compiler (`Veldanava/Veldora/`) is too complex to port, write a lightweight recursive-descent parser in TypeScript sufficient for semantic token extraction (you don't need full codegen, just enough AST for token types).
- The prompt assumes workspace root: the repository root (the directory containing `CMakeLists.txt`).
