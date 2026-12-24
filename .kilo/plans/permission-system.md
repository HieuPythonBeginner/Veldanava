# Kế hoạch: cấp phép cho quyền trong Veldanava

> **Trạng thái: đã cài đặt.** Quy tắc đầy đủ nằm ở [docs/design/licensing.md](../../docs/design/licensing.md). Bảng từ khóa nằm ở [docs/KEYWORDS.md](../../docs/KEYWORDS.md). Tài liệu này chỉ tóm tắt những gì đã chốt.

## Mục tiêu

Mọi thứ chương trình dùng phải được cấp phép tường minh:

- Từ khóa phải được khai báo trong khối `Genesis:`.
- Toán tử, kiểu, hàm dựng sẵn, hàm do người dùng viết, phạm vi và loại biến phải được cấp phép trong khối `Sanction:`.
- Không có cấp phép ngầm. Ngoại lệ duy nhất là `@star_king`, chỉ miễn khai báo `Genesis:`, và chỉ dùng khi thật cần (ví dụ `Initialize_Heaven`).

## Ví dụ hiện hành

Các khối dưới đây đã được biên dịch và chạy bằng `build/veldanc`.

Khai báo tối thiểu, cấp phép cho `establish` và kiểu `origin_integer32`:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
    invoke;
;

Sanction:
    revelation();
    establish;
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    establish origin_integer32 x = 42;
    revelation(x);
;
```

Hàm trong module, phải nhập bằng `Incorporate` và cấp phép đủ tên:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
;

Incorporate math;

Sanction:
    math<->max();
    revelation();
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    revelation(math<->max(3, 7));
;
```

Logic với `verdict` / `nextlaw` và các toán tử `conjunction`, `alternity`, `antithesis`:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    verdict;
    nextlaw;
    invoke;
    establish;
;

Sanction:
    revelation();
    establish;
    judgment;
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    establish judgment a = veracious;
    establish judgment b = fallacious;
    verdict a conjunction b:
        revelation(1);
    ;
    nextlaw a alternity b:
        revelation(2);
    ;
    nextlaw antithesis b:
        revelation(3);
    ;
;
```

Hàm do người dùng viết phải dùng `Sanc_invoke` trong `Sanction:`:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    deliverance;
    invoke;
;

Sanction:
    origin_integer32;
    Omniversal_Providence;
    unification;
    revelation();
    Sanc_invoke myfunc();
;

Omniversal_Providence invoke myfunc() -> origin_integer32:
    deliverance 1;
;

Omniversal_Providence invoke main():
    revelation(myfunc() + 1);
;
```

## Cú pháp bị từ chối

Các dạng sau không còn được chấp nhận. Trình biên dịch báo lỗi tương ứng:

```text
Omniversal_Providence invoke main():
    genesis establish origin_integer32 x = 42;   // [PARSE ERROR] tiền tố 'genesis' đã bỏ: viết trần 'establish' và khai báo nó trong khối Genesis:
;
```

```text
verdict (x > 0):                                 // [PARSE ERROR] 'verdict (' không hợp lệ: viết 'verdict cond:' không có ngoặc bao quanh điều kiện
```

```text
Sanction:
    operators:                                   // [PARSE ERROR] unexpected ':' — Sanction là danh sách phẳng, không có nhóm operators / funcs / oop
        unification;
    funcs:
        revelation();
;
```

## Việc còn lại

- Các mục còn mở về ngôn ngữ và tài liệu được theo dõi ở [TODO.md](../../TODO.md). Kế hoạch này không ghi thêm việc nào.
