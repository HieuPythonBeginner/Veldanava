# Veldora Language Support

Tô màu cú pháp, theme và các tính năng LSP cho ngôn ngữ **Veldora** (rồng vàng) trong Visual Studio Code.

> Veldora có cú pháp kiểu tiếng Anh, khác hẳn Veldanava (không có `Genesis:`, `Sanction:`, `genesis`) và khác Velzard, Velgrynd.

---

## Ngôn ngữ

- Đuôi tệp: `.veldora`. Chú thích: `#`.
- Cú pháp: câu lệnh kết thúc bằng `;`, toán tử viết thành từ (`equals`, `less_than`, `add`...), khối rẽ nhánh và vòng lặp kết thúc bằng `end`.
- Trạng thái: **đóng băng tạm thời**. Không build mặc định, xem `docs/design/veldora.md`.

## Từ khóa (theo `Veldora/src/frontend/lexer/lexer.cpp`)

- **Khai báo và hàm:** `let`, `be`, `func`, `return`
- **Số học:** `add`, `subtract`, `multiply`, `divide`
- **So sánh:** `equals`, `not_equals`, `less_than`, `greater_than`, `less_or_equal`, `greater_or_equal`
- **Logic:** `and`, `or`, `not`
- **Điều khiển:** `if`, `then`, `else`, `end`, `while`, `begin`
- **In ra:** `say`

Veldora không có từ khóa kiểu dữ liệu.

## Ví dụ

Ví dụ lấy từ `tests/test_veldora_lang.veldora`. Lưu ý: binary Veldora hiện không build được, nên ví dụ này chưa được chạy lại khi viết README.

```veldora
# Veldora Language Test

say "Hello from Veldora!";

let x equals 10;
let y equals 20;

if x less_than y then
    say "x < y";
else
    say "x >= y";
end

while x greater_than 0 then
    say x;
    let x equals x subtract 1;
end
```

## Giới hạn đã biết

- Grammar tô màu chưa có 8 từ khóa của lexer: `be`, `divide`, `not_equals`, `less_or_equal`, `greater_or_equal`, `and`, `or`, `not`.
- Build với `-DVEL_BUILD_VELDORA=ON` báo lỗi biên dịch trong `Veldora/src/backend/hybrid/hybrid.cpp` (không liên quan README).

---

## Cài đặt (cục bộ)

1. Đóng gói thư mục extension thành `.vsix` hoặc cài thủ công.
2. VS Code: `Extensions` → `...` → `Install from VSIX`.

## Đóng gói

```bash
npm install -g @vscode/vsce
vsce package
```
