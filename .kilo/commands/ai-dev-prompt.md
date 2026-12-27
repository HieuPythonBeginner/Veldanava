# Veldanava Developer Prompt

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ, có thể dùng cú pháp cũ (đã có bảng đổi tên Veldanava). Tên từ khóa hiện tại: [KEYWORDS.md](../../docs/KEYWORDS.md).

## Quy tắc làm việc
- **Output ngắn gọn**: ≤20 dòng mỗi message
- **Đọc file trước khi sửa**: Luôn dùng `read()` tool trước `edit()`
- **Không dùng bash để sửa code**
- **Build test sau mỗi batch sửa**: `cmake --build build --target veldanc 2>&1 | tail -5`

## Kiến trúc
```
src/
├── frontend/
│   ├── lexer/     ← Tokenizer + indent handling
│   ├── parser/    ← Parser → AST
│   └── ast/       ← AST node types
├── middle/
│   └── ownership/ ← OwnershipContext
└── backend/
    └── native/    ← AST → mã máy x86-64 (Linux, Windows PE, baremetal)
```

## Build & Run
```bash
cmake -B build -S .
cmake --build build --target veldanc
./build/veldanc
```

## Syntax indent-based
- Block bằng indent, kết thúc bằng `;`
- Từ khóa: xem [KEYWORDS.md](../../docs/KEYWORDS.md) (`establish`, `endure`, `verdict`, `nextlaw`, `deliverance`, `invoke`)

## File tham khảo
1. `docs/LANGUAGE_RULES.md` — Cú pháp Veldanava
2. `src/frontend/ast/ast.h` — AST node types
3. `Veldanava/compiler/src/backend/native/native_codegen.cpp` — Codegen native