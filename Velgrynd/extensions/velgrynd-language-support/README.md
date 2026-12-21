# Velgrynd Language Support

Tô màu cú pháp cho ngôn ngữ **Velgrynd** (rồng lửa thiêu đốt) trong Visual Studio Code.

> Velgrynd có cú pháp và grammar riêng. Không liên quan đến cú pháp Veldanava (`Genesis:`, `Sanction:`, `Primordial_Regalia`).

---

## Ngôn ngữ

- Đuôi tệp: `.velgrynd`. Trình biên dịch từ chối đuôi khác.
- Chú thích: `//`.
- Trạng thái: hiện là **demo JIT**. Parser nhận các từ khóa rồng, nhưng chưa sinh mã GPU thật. Đích GPU (shader) mới ở bản thiết kế, xem `docs/design/velgrynd.md`.

## Từ khóa (theo `Velgrynd/src/frontend/lexer/lexer.cpp`)

- **Điều khiển:** `if`, `else`, `elif`, `while`, `for`, `in`, `break`, `continue`, `return`
- **Khai báo:** `let`, `const`, `var`, `func`, `class`, `struct`
- **Kiểu:** `i32`, `i64`, `u32`, `u64`, `f32`, `f64`, `bool`, `string`, `char`, `void`
- **Logic:** `and`, `or`, `not`
- **Nhóm rồng (dragon keywords):** `ignite`, `accelerate`, `overdrive`, `burst`, `parallel`, `scorch`, `blaze`, `warp`, `inferno`, `leap`

Grammar tô màu đầy đủ các từ trên.

## Ví dụ (đã biên dịch với `velgrynd_JIT`)

```velgrynd
func scale(a, b) {
    return a * b;
}

ignite;

let x = 10;
let y = scale(x, 3);

overdrive;

let i = 0;
while (i < 5) {
    i = i + 1;
}

burst scale;
```

Kết quả: `[OK] JIT compiled g1.velgrynd (416 bytes)`. JIT biên dịch chương trình, không in giá trị khi chạy.

Lưu ý: điều kiện `while` nằm trong ngoặc tròn, như trong ví dụ.

---

## Cài đặt (cục bộ)

1. Đóng gói thư mục extension thành `.vsix` hoặc cài thủ công.
2. VS Code: `Extensions` → `...` → `Install from VSIX`.

## Đóng gói

```bash
npm install -g @vscode/vsce
vsce package
```
