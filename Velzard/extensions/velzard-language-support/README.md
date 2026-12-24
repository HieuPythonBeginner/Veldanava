# Velzard Language Support

Tô màu cú pháp cho ngôn ngữ **Velzard** (rồng băng) trong Visual Studio Code.

> Velzard có cú pháp và grammar riêng. Không liên quan đến cú pháp Veldanava (`Genesis:`, `Sanction:`, `Primordial_Regalia`).

---

## Ngôn ngữ

- Đuôi tệp: `.velzard`. Trình biên dịch từ chối đuôi khác.
- Chú thích: `//`.
- Trạng thái: interpreter C++ hiện tại là ngôn ngữ đa dụng. Thiết kế HDL (mô tả mạch, có clock và tín hiệu) mới ở bản đề xuất, chưa triển khai. Xem `docs/design/velzard.md`.

## Từ khóa (theo `Velzard/src/frontend/lexer/lexer.cpp`)

- **Điều khiển:** `if`, `else`, `elif`, `while`, `for`, `in`, `break`, `continue`, `return`
- **Khai báo:** `let`, `const`, `var`, `func`, `class`, `struct`
- **Kiểu:** `i32`, `i64`, `u32`, `u64`, `f32`, `f64`, `bool`, `string`, `char`, `void`
- **Logic:** `and`, `or`, `not`
- **Nhóm băng (dragon keywords):** `freeze`, `thaw`, `crystal`, `preserve`, `suspend`, `fixation`, `still`, `frost`, `eternal`, `absolute`

Grammar tô màu đầy đủ các từ trên.

## Ví dụ (đã chạy với `velzard_Interpreter`)

```velzard
func add(a, b) {
    return a + b;
}

let r = add(2, 3);
return r * 10;
```

Kết quả: `[OK] Interpreted ... (result=50)`.

Lưu ý khi viết:

- `if` bắt buộc có ngoặc: `if (y > 10) { ... }`. Viết `if y > 10 { ... }` sẽ báo lỗi cú pháp.
- Các câu lệnh ở mức trên cùng chạy theo thứ tự. `return` ở mức trên cùng dừng chương trình và trả về giá trị, giá trị này được in làm `result`.
- Hàm `func` không tự chạy. Phải gọi từ mã ở mức trên cùng.

---

## Cài đặt (cục bộ)

1. Đóng gói thư mục extension thành `.vsix` hoặc cài thủ công.
2. VS Code: `Extensions` → `...` → `Install from VSIX`.

## Đóng gói

```bash
npm install -g @vscode/vsce
vsce package
```
