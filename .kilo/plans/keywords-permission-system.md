# Kế hoạch: từ khóa và hệ thống cấp phép

> **Trạng thái: đã cài đặt.** Bảng từ khóa đầy đủ: [docs/KEYWORDS.md](../../docs/KEYWORDS.md). Quy tắc cấp phép: [docs/design/licensing.md](../../docs/design/licensing.md). Ví dụ chạy được: [permission-system.md](permission-system.md).

## Những gì đã chốt

- **Từ khóa viết trần, không tiền tố.** Từ khóa dùng trong chương trình phải được khai báo trong khối `Genesis:`. Tiền tố `genesis` đã bỏ và bị từ chối.
- **`Sanction:` là danh sách phẳng.** Không có nhóm `operators:` / `funcs:` / `oop:`. Mỗi mục là một quyền: toán tử, kiểu, loại biến, phạm vi, hàm, class, struct, hàm dựng sẵn hoặc lệnh có cấp phép.
- **Cấp phép đúng dạng.** Hàm dựng sẵn dùng `name();`. Hàm do người dùng viết dùng `Sanc_invoke name();`. Class dùng `Sanc_genus Name();`, struct dùng `Sanc_composaggregate Name();`.
- **Điều kiện không ngoặc.** `verdict cond:` và `endure cond:` không có ngoặc bao quanh điều kiện. `verdict (cond):` bị từ chối.
- **Logic dùng từ khóa riêng.** `conjunction`, `alternity`, `antithesis`, không dùng `and`, `or`, `not`.
- **Ngoại lệ duy nhất: `@star_king`.** Miễn khai báo `Genesis:`, không miễn `Sanction:`. Chỉ dùng khi thật cần, ví dụ cho `Initialize_Heaven`.
- **`Initialize_Heaven;`** cần `@star_king`, `#Beginning_Eden`, một biến `@dragonoid` đã khai báo trước đó, và `Initialize_Heaven;` trong `Sanction:`. Không đặt trong `Genesis:`.

## Kiểm tra hiện tại

Chạy từ gốc repo với `build/veldanc` vừa build:

- `tests/test_runner.py`: tất cả test pass.
- `tests/docs_examples_test.py`: mọi khối ví dụ trong README và docs biên dịch và chạy đúng.

## Phạm vi còn mở

Các mục này chưa được xác nhận bằng test riêng và cần kiểm tra trước khi đóng:

- Danh sách hàm dựng sẵn cần `Sanction:` có gồm toán tử và enum không.
- Mức phủ native so với VM: xem [README.md](../../README.md), mục giới hạn đã biết.
