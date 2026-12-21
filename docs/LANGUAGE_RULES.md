# Veldanava Language Rules

> Tài liệu quy tắc ngắn, bản đối chiếu với trình biên dịch hiện tại. Đặc tả đầy đủ từ khóa: [KEYWORDS.md](KEYWORDS.md). Ví dụ đầy đủ: [QUICKSTART.md](QUICKSTART.md). Cú pháp tổng quan: [README.md](../README.md).

## 1. Quy tắc cú pháp chung

- Khối theo thụt lề. Không dùng `{}`.
- Mọi khối và mọi câu lệnh kết thúc bằng `;`.
- Điều kiện của `verdict`, `nextlaw`, `endure` không đặt trong ngoặc: `verdict x > 0:` đúng, `verdict (x > 0):` là lỗi.
- Mỗi file bắt đầu bằng header hai dòng:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden
```

## 2. Khai báo: `Genesis:` và `Sanction:`

Không có khai báo ngầm. Mọi thứ file dùng phải được khai báo tường minh.

- **`Genesis:`** liệt kê từ khóa được dùng trong file. Từ khóa viết trần, không có tiền tố. Thiếu khai báo thì báo lỗi `keyword '…' chưa được khai báo`.
- **`Sanction:`** cấp phép toán tử, hàm dựng sẵn, hàm/class/struct do bạn viết, kiểu, loại biến và phạm vi.

*Ví dụ đầy đủ (biên dịch được):*

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
;

Sanction:
    revelation();
    Primordial_Actuation;
    Existential_Archetype;
    Omniversal_Providence;
    establish;
    Sanc_invoke add();
;
```

Quy tắc của `Sanction:`:

| Mục | Ý nghĩa |
|---|---|
| `Primordial_Actuation;` | Mọi toán tử số học (`+ - * / %`) |
| `Existential_Archetype;` | Mọi kiểu dữ liệu (`origin_integer32`, `judgment`, ...) |
| `Ontological_Dominion;` | Mọi phạm vi truy cập |
| `establish;`, `immutable;`, `vessel_of_creation;` | Loại biến |
| `revelation();` | Hàm dựng sẵn in giá trị |
| `Sanc_invoke name();` | Hàm do bạn viết. Bắt buộc có `()`, tên và ngoặc viết liền nhau |
| `Sanc_genus Name();` | Class do bạn viết |
| `Sanc_composaggregate Name();` | Struct do bạn viết |
| `module<->name();` | Hàm của module, ví dụ `math<->sqrt();` |

Ngoại lệ duy nhất: **`@star_king`** (chế độ tối cao, cần `#Pre_Descent Primordial_Regalia`) miễn khai báo `Genesis:`. Chỉ dùng khi thật cần, ví dụ cho `Initialize_Heaven`.

## 3. Phạm vi truy cập

Hàm, class, struct và thành viên bắt buộc có phạm vi, đặt ngay trước khai báo. Ví dụ dưới đây dùng `Sanction:` như mục 2 (`@star_king` bỏ qua `Genesis:`):

- `Omniversal_Providence` (public)
- `Celestial_Innheritance` (protected)
- `Genesis_Imperium` (private)

*Ví dụ đầy đủ (biên dịch được):*

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
;

Sanction:
    revelation();
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    revelation(1);
;
```

## 4. Điều khiển luồng

File đầy đủ (đã chạy, in `1`):

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    verdict;
    nextlaw;
    otherwise;
;

Sanction:
    revelation();
    Existential_Archetype;
    Omniversal_Providence;
    establish;
;

Omniversal_Providence invoke main():
    establish origin_integer32 x = 10;
    verdict x > 0:
        revelation(1);
    ;
    nextlaw x < 0:
        revelation(2);
    ;
    otherwise:
        revelation(3);
    ;
;
```

- `verdict` / `nextlaw` / `otherwise`: rẽ nhánh. Mỗi nhánh kết thúc bằng `;` cùng thụt lề với tiêu đề.
- `endure cond:` ... `;`: vòng lặp `while`.
- `traverse i belong domain_span(n):` ... `;`: lặp qua dãy số.

Cần khai báo `verdict`, `nextlaw`, `otherwise`, `endure`, `traverse`, `belong` trong `Genesis:` khi file dùng chúng.

## 5. Toán tử logic

Viết bằng từ, không cần khai báo trong `Sanction:`:

| Từ | Nghĩa |
|---|---|
| `conjunction` | và |
| `alternity` | hoặc |
| `antithesis` | phủ định |

Giá trị logic là `veracious` (đúng) và `fallacious` (sai), kiểu `judgment`.

## 6. Module và hàm dựng sẵn

- `Incorporate math;` nạp module toán học. Hàm của module gọi dạng `math<->sqrt(16)`, và phải được cấp phép trong `Sanction:`.
- `revelation(expr);` in giá trị ra stdout, cần `revelation();` trong `Sanction:`.

## 7. Chạy file

```bash
./build/veldanc hello.veldanava      # biên dịch và chạy trên VM
./build/velrun hello.veldanava       # trình điều phối theo phần mở rộng
```
