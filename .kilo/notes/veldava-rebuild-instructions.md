# Veldanava Rebuild Instructions

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ, có thể dùng cú pháp cũ (đã có bảng đổi tên Veldanava). Tên từ khóa hiện tại: [KEYWORDS.md](../../docs/KEYWORDS.md).

## Mục đích
Hướng dẫn rebuild toàn bộ extensions từ source code khi cần thiết (máy mới, rebuild VSIX...).

## Prerequisites
- Node.js >= 18
- npm
- vsce (VS Code Extension Manager): `npm install -g vsce`

---

## Cách rebuild từ đầu

### Bước 1: Install dependencies
```bash
# Chạy trong từng thư mục extension:
cd Veldanava/extensions/veldanava-syntax && npm install
cd Veldora/extensions/veldora-language-support && npm install
cd Velgrynd/extensions/velgrynd-language-support && npm install
cd Velzard/extensions/velzard-language-support && npm install
```

### Bước 2: Compile TypeScript → JavaScript
```bash
cd Veldanava/extensions/veldanava-syntax && npm run compile
cd Veldora/extensions/veldora-language-support && npm run compile
cd Velgrynd/extensions/velgrynd-language-support && npm run compile
cd Velzard/extensions/velzard-language-support && npm run compile
```

### Bước 3: Package VSIX (nếu cần upload marketplace)
```bash
cd Veldanava/extensions/veldanava-syntax && vsce package --out veldanava-star-king-dragon-1.9.0.vsix
cd Veldora/extensions/veldora-language-support && vsce package --out veldora-storm-1.9.0.vsix
cd Velgrynd/extensions/velgrynd-language-support && vsce package --out velgrynd-language-support-1.9.0.vsix
cd Velzard/extensions/velzard-language-support && vsce package --out velzard-language-support-1.9.0.vsix
cd Veldanava/extensions/veldanava-universe && vsce package --out veldanava-universe-1.9.0.vsix
```

---

## Cấu trúc thư mục

```
Veldanava/
├── Veldanava/extensions/
│   ├── veldanava-syntax/          # Veldanava extension (syntax + LSP + theme)
│   │   ├── package.json
│   │   ├── server/                # LSP server (parser, hover, completion, diagnostics, semanticTokens)
│   │   ├── src/                   # VS Code client (extension.ts)
│   │   ├── syntaxes/              # TextMate grammar
│   │   └── themes/                # Veldanava Starfield theme
│   └── veldanava-universe/        # Extension pack (cài 4 extensions cùng lúc)
│       └── package.json
├── Veldora/extensions/
│   └── veldora-language-support/  # Veldora extension (syntax + LSP + theme)
│       ├── package.json
│       ├── server/
│       ├── src/
│       ├── syntaxes/
│       └── themes/
├── Velgrynd/extensions/
│   └── velgrynd-language-support/ # Velgrynd extension (syntax + LSP + theme)
│       ├── package.json
│       ├── server/
│       ├── src/
│       ├── syntaxes/
│       └── themes/
└── Velzard/extensions/
    └── velzard-language-support/  # Velzard extension (syntax + LSP + theme)
        ├── package.json
        ├── server/
        ├── src/
        ├── syntaxes/
        └── themes/
```

---

## Lưu ý

- Không cần push `node_modules/`, `out/`, `*.vsix` lên Git
- Mỗi extension có thể cài riêng hoặc cài qua pack `veldanava-universe`
- Mỗi extension tự cài đủ: Syntax Highlighting + Theme + LSP Intelligence
