# VS Code Syntax Highlighting — Quy trình tô màu code

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ, có thể dùng cú pháp cũ (đã có bảng đổi tên Veldanava). Tên từ khóa hiện tại: [KEYWORDS.md](../../docs/KEYWORDS.md).

Ghi chú cho extension Veldanava (`Veldanava/extensions/veldanava-syntax/`).

VS Code tô màu code qua 3 block bắt buộc trong `package.json` của extension, tất cả nằm dưới `contributes`:

## Block 1 — `contributes.languages` (khai báo ngôn ngữ)
```json
"languages": [
  {
    "id": "veldanava",
    "aliases": ["Veldanava", "veldanava"],
    "extensions": [".veldanava"],
    "configuration": "./language-configuration.json"
  }
]
```
→ Nói VS Code: "đuôi `.veldanava` thuộc ngôn ngữ `veldanava`". Thiếu block này → mở file không biết ngôn ngữ → không tô màu.

## Block 2 — `contributes.grammars` (gán bộ tô màu)
```json
"grammars": [
  {
    "language": "veldanava",
    "scopeName": "source.veldanava",
    "path": "./syntaxes/veldanava.tmLanguage.json"
  }
]
```
→ Nói VS Code: "ngôn ngữ `veldanava` dùng grammar file này để tô màu".

## Block 3 — file `syntaxes/*.tmLanguage.json` (định nghĩa chỉ thị tô màu)
TextMate grammar. Mỗi rule = `match` (regex bắt token) + `name` (scope, ví dụ `keyword.permission.pre-descent`):
```json
{ "name": "keyword.permission.pre-descent", "match": "#Pre_Descent\\b" }
```
VS Code chạy regex lên code, gán scope cho token. Theme map scope → màu.

## Block 4 (tùy chọn) — `contributes.themes`
Map scope → màu cụ thể. Không có vẫn tô màu được nhờ theme mặc định của VS Code (Dark+...).

## Luồng hoạt động
```
mở file .veldanava
  → block 1: nhận diện ngôn ngữ = veldanava
  → block 2: load grammar (tmLanguage.json)
  → block 3: regex quét code, gán scope (vd keyword.permission.pre-descent)
  → block 4 / theme đang dùng: scope → màu
  → code hiện màu
```

## Lỗi sai phổ biến (chính là bug của ext cũ)
- Để `languages`/`grammars` ở **top-level** package.json thay vì trong `contributes` → VS Code bỏ qua hoàn toàn → không tô màu. (Đã sửa ở bản 1.0.3.)
- Quên `extensions: [".veldanava"]` → file không được associate.
- `scopeName` trong grammar không khớp `scopeName` trong block 2.

## Tóm lại
Bắt buộc: block 1 + block 2 + file grammar (block 3). Block 4 (theme) chỉ để chỉ định màu riêng, không có vẫn tô màu được.
