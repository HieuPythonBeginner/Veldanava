# LSP Features Implementation Prompt

## Mục tiêu
Thêm 4 tính năng LSP cho 4 ngôn ngữ: **Veldanava**, **Velgrynd**, **Velzard**, **Veldora**.

## Tính năng cần implement
1. **Hover** — hiện thông tin biến/hàm khi hover
2. **Go to Definition** — Ctrl+Click nhảy đến declaration
3. **Diagnostics** — báo lỗi cú pháp real-time
4. **Completion** — gợi ý tên biến/hàm khi gõ

---

## Yêu cầu chung cho 4 ngôn ngữ

### Mỗi extension cần có:
- `server/parser.ts` — lightweight parser → AST
- `server/semanticTokens.ts` — AST walker → semantic tokens
- `server/hover.ts` — AST walker → hover info
- `server/definition.ts` — AST walker → definition location
- `server/diagnostics.ts` — parser error → diagnostics
- `server/completion.ts` — scope analysis → completion items
- `server/server.ts` — LSP server với đầy đủ capabilities
- `src/extension.ts` — VS Code client spawn server

### LSP Server capabilities cần khai báo:
```ts
capabilities = {
  textDocumentSync: 1,
  semanticTokensProvider: { full: true, legend },
  hoverProvider: true,
  definitionProvider: true,
  diagnosticProvider: { interFileDependencies: false, workspaceDiagnostics: false },
  completionProvider: { triggerCharacters: ['.', '('] }
}
```

---

## VELDORA — Tham chiếu implementation

### Parser (đã có)
- File: `server/parser.ts`
- Token types: Ident, Number, String, Let, Be, Add, Subtract, Multiply, Divide, Equals, NotEquals, LessThan, GreaterThan, LessOrEqual, GreaterOrEqual, And, Or, Not, If, Then, Else, End, While, Begin, Say, Func, Return, LeftParen, RightParen, Comma, Colon, Dot, Newline, Indent, Dedent, Eof, Error
- AST nodes: Program, LetStmt, SayStmt, IfStmt, WhileStmt, FuncDecl, ReturnStmt, ExprStmt, BinaryExpr, UnaryExpr, CallExpr, IdentExpr, NumberExpr, StringExpr, Block, MemberExpr

### Semantic Tokens (đã có)
- Types: `variable`, `parameter`, `property`, `enumMember`, `function`
- Modifiers: `readOnly`, `static`, `declaration`, `defaultLibrary`

### Hover (cần thêm)
```ts
// server/hover.ts
export function getHover(ast: ProgramNode, line: number, col: number): string | null {
  const node = findNodeAt(ast, line, col);
  if (!node) return null;
  
  if (node.kind === NodeKind.IdentExpr) {
    return `Variable: ${node.name}`;
  }
  if (node.kind === NodeKind.FuncDecl) {
    return `Function: ${node.name}(${node.params.join(', ')})\nLine: ${node.line}`;
  }
  if (node.kind === NodeKind.MemberExpr) {
    return `Property: ${node.property.name} of ${node.object}`;
  }
  return null;
}
```

### Go to Definition (cần thêm)
```ts
// server/definition.ts
export function findDefinition(ast: ProgramNode, line: number, col: number): { line: number; col: number } | null {
  const node = findNodeAt(ast, line, col);
  if (!node || node.kind !== NodeKind.IdentExpr) return null;
  
  const def = findDeclaration(ast, node.name);
  if (def) return { line: def.line, col: def.col };
  return null;
}
```

### Diagnostics (cần thêm)
```ts
// server/diagnostics.ts
export function getDiagnostics(src: string): Diagnostic[] {
  try {
    const ast = parseSource(src);
    return [];
  } catch (e) {
    return [{
      message: e.message,
      range: { start: { line: 0, character: 0 }, end: { line: 0, character: 0 } },
      severity: DiagnosticSeverity.Error
    }];
  }
}
```

### Completion (cần thêm)
```ts
// server/completion.ts
export function getCompletions(ast: ProgramNode, line: number, col: number): CompletionItem[] {
  const scope = getScopeAt(ast, line, col);
  const items: CompletionItem[] = [];
  
  for (const name of scope.variables) {
    items.push({ label: name, kind: CompletionItemKind.Variable });
  }
  for (const name of scope.functions) {
    items.push({ label: name, kind: CompletionItemKind.Function });
  }
  return items;
}
```

---

## VELDANAVA — Cần implement mới

### Tham chiếu AST
- File: `src/ast/ast.h`
- Nodes: ProgramNode, VarDeclNode, FuncDefNode, IfNode, WhileNode, SayNode, ReturnNode, BinaryExprNode, UnaryExprNode, CallExprNode, IdentExprNode, NumberExprNode, StringExprNode, MemberExprNode, BlockNode

### Keywords
- `biến`, `là`, `nếu`, `thì`, `kết_thúc`, `trong_khi`, `in`, `hàm`, `trả_về`, `bắt_đầu`

### Operators
- `cộng`, `trừ`, `nhân`, `chia`, `bằng`, `khác`, `nhỏ_hơn`, `lớn_hơn`, `và`, `hoặc`

### Scope rules
- Biến: `biến x là 10`
- Hàm: `hàm tên() ... kết_thúc`
- Tham số: trong `()` sau tên hàm
- Member: `obj.thuộc_tính`

---

## VELGRYND — Cần implement mới

### Tham chiếu AST
- File: `src/ast/ast.h`
- Nodes: ProgramNode, VarDeclNode, FuncDefNode, IfNode, WhileNode, PrintNode, ReturnNode, BinaryExprNode, UnaryExprNode, CallExprNode, IdentExprNode, NumberExprNode, StringExprNode, MemberExprNode, BlockNode

### Keywords
- `var`, `if`, `then`, `else`, `end`, `while`, `print`, `func`, `return`

### Operators
- `plus`, `minus`, `times`, `divide`, `equals`, `not_equals`, `less`, `greater`, `and`, `or`

### Scope rules
- Biến: `var x = 10`
- Hàm: `func tên() ... end`
- Tham số: trong `()` sau tên hàm
- Member: `obj.thuộc_tính`

---

## VELZARD — Cần implement mới

### Tham chiếu AST
- File: `src/ast/ast.h`
- Nodes: ProgramNode, VarDeclNode, FuncDefNode, IfNode, WhileNode, SayNode, ReturnNode, BinaryExprNode, UnaryExprNode, CallExprNode, IdentExprNode, NumberExprNode, StringExprNode, MemberExprNode, BlockNode

### Keywords
- `let`, `if`, `then`, `else`, `end`, `while`, `say`, `func`, `return`

### Operators
- `add`, `sub`, `mul`, `div`, `eq`, `neq`, `lt`, `gt`, `and`, `or`

### Scope rules
- Biến: `let x = 10`
- Hàm: `func tên() ... end`
- Tham số: trong `()` sau tên hàm
- Member: `obj.thuộc_tính`

---

## Cấu trúc thư mục cho mỗi extension

```
extensions/<language>-language-support/
├── package.json
├── tsconfig.json
├── syntaxes/<language>.tmLanguage.json
├── themes/<language>.json
├── src/
│   └── extension.ts
└── server/
    ├── parser.ts
    ├── semanticTokens.ts
    ├── hover.ts
    ├── definition.ts
    ├── diagnostics.ts
    ├── completion.ts
    └── server.ts
```

---

## Hướng dẫn implement

### Bước 1: Port parser từ C++ sang TypeScript
- Đọc AST header file của từng ngôn ngữ
- Viết lexer đơn giản theo precedence climbing
- Viết recursive descent parser
- Đảm bảo parse được test cases trong `tests/positive/`

### Bước 2: Semantic Tokens
- Walk AST và classify identifiers
- Types: `variable`, `parameter`, `property`, `function`
- Emit theo LSP encoding

### Bước 3: Hover
- Tìm node tại (line, col)
- Trả về string description

### Bước 4: Go to Definition
- Tìm declaration của identifier
- Trả về {line, col} của declaration site

### Bước 5: Diagnostics
- Capture parser errors
- Map về Diagnostic[] với range ước lượng

### Bước 6: Completion
- Lấy current scope tại cursor position
- Return tất cả variables/functions đang visible

### Bước 7: Theme + Grammar
- TextMate grammar với official scopes
- `variable.other.readwrite`, `variable.parameter`, `variable.other.property`, `entity.name.function`
- Theme `tokenColors` và `semanticTokenColors`

### Bước 8: Build & Test
- `tsc -p ./` compile
- `vsce package` build VSIX
- Test trong VS Code với file mẫu

---

## Lưu ý quan trọng

1. **Không dùng custom semantic token names** — chỉ dùng official: `variable`, `parameter`, `property`, `function`, `method`, `class`, `enum`, `enumMember`, `macro`, `decorator`
2. **TextMate grammar phải có fallback** — nếu LSP lỗi, vẫn phải highlight được qua TextMate
3. **Parser đơn giản hóa** — không cần 100% giống C++ parser, chỉ cần đủ cho LSP features cơ bản
4. **Scope tracking** — cần track block scope để phân biệt local vs global variables
5. **Error recovery** — parser nên cố gắng parse tiếp sau lỗi để trả về nhiều diagnostics

---

## File tham chiếu

- Veldora AST: `Veldora/src/frontend/ast/ast.h`
- Veldanava AST: `Veldanava/Veldanava/src/ast/ast.h`
- Velgrynd AST: `Velgrynd/Velgrynd/src/ast/ast.h`
- Velzard AST: `Velzard/Velzard/src/ast/ast.h`
- Veldora extension đã có: `Veldora/extensions/veldora-language-support/`
