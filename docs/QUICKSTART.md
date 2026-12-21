# Veldanava Quick Start

> Các ví dụ dưới đây đã được biên dịch và chạy với trình biên dịch hiện tại. Đặc tả từ khóa: [KEYWORDS.md](KEYWORDS.md); cú pháp tổng quan: [README.md](../README.md).

## 1. Build

```bash
cmake -B build -S .
cmake --build build --target veldanc
```

## 2. Install (optional)

```bash
# Cách 1: System-wide (cần sudo)
sudo cmake --build build --target install

# Cách 2: Auto-detect
./install.sh
```

## 3. Run file

```bash
# Direct (chỉ compiler mode)
./build/veldanc hello.veldanava

# Hoặc dùng unified driver (tự động theo extension)
./build/velrun hello.veldanava
./build/velrun hello.veldora
./build/velrun hello.velzard
./build/velrun hello.velgrynd
```

## 4. Cú pháp cơ bản

Mọi ví dụ dưới đây là file đầy đủ, đã biên dịch và chạy với trình biên dịch hiện tại. Quy tắc chung:

- Header hai dòng `#Pre_Descent Primordial_Regalia` và `#Beginning_Eden` ở đầu file.
- Từ khóa viết trần, nhưng phải được khai báo trong khối `Genesis:` (ví dụ `verdict;`).
- Toán tử, hàm, kiểu, loại biến, class phải được cấp phép trong `Sanction:`.
- Hàm cần phạm vi: `Omniversal_Providence invoke ...`.

Chi tiết từng từ khóa: [KEYWORDS.md](KEYWORDS.md).

### Hello World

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
    revelation(42);
;
```

Kết quả: `42`

### Biến

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
;

Sanction:
    revelation();
    Existential_Archetype;
    Primordial_Actuation;
    Omniversal_Providence;
    establish;
;

Omniversal_Providence invoke main():
    establish origin_integer32 x = 42;
    establish origin_integer32 y = x + 1;
    revelation(y);
;
```

Kết quả: `43`

### Toán tử số học

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
;

Sanction:
    revelation();
    Existential_Archetype;
    Primordial_Actuation;
    Omniversal_Providence;
    establish;
;

Omniversal_Providence invoke main():
    establish origin_integer32 a = 10;
    establish origin_integer32 b = 3;
    revelation(a + b);
    revelation(a - b);
    revelation(a * b);
    revelation(a / b);
    revelation(a % b);
;
```

Kết quả: ```
13
7
30
3
1
```

### If / nextlaw / otherwise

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

Kết quả: `1`

### endure (vòng lặp while)

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    endure;
;

Sanction:
    revelation();
    Existential_Archetype;
    Primordial_Actuation;
    Omniversal_Providence;
    establish;
;

Omniversal_Providence invoke main():
    establish origin_integer32 i = 0;
    endure i < 5:
        revelation(i);
        i = i + 1;
    ;
;
```

Kết quả: ```
0
1
2
3
4
```

### traverse … belong domain_span

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    traverse;
    belong;
;

Sanction:
    domain_span();
    revelation();
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    traverse i belong domain_span(5):
        revelation(i);
    ;
;
```

Kết quả: ```
0
1
2
3
4
```

### Hàm

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    deliverance;
;

Sanction:
    revelation();
    Existential_Archetype;
    Primordial_Actuation;
    Omniversal_Providence;
    establish;
    Sanc_invoke add();
;

Omniversal_Providence invoke add(a: origin_integer32, b: origin_integer32) -> origin_integer32:
    deliverance a + b;
;

Omniversal_Providence invoke main():
    revelation(add(5, 3));
;
```

Kết quả: `8`

### Mảng

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
;

Sanction:
    revelation();
    Existential_Archetype;
    Omniversal_Providence;
    establish;
;

Omniversal_Providence invoke main():
    establish origin_integer32[] arr = [1, 2, 3];
    revelation(arr[0]);
    arr[0] = 99;
    revelation(arr[0]);
;
```

Kết quả: ```
1
99
```

### Toán tử logic

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    verdict;
    nextlaw;
;

Sanction:
    revelation();
    Existential_Archetype;
    Omniversal_Providence;
    establish;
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

Kết quả: `2`

### Thư viện math

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Incorporate math;
Incorporate revelation;

Genesis:
    invoke;
;

Sanction:
    revelation();
    Omniversal_Providence;
    math<->sqrt();
;

Omniversal_Providence invoke main():
    revelation(math<->sqrt(16));
;
```

Kết quả: `4`

### Class (genus)

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    genus;
    deliverance;
;

Sanction:
    revelation();
    Existential_Archetype;
    Primordial_Actuation;
    Omniversal_Providence;
    establish;
    Sanc_genus Point();
    Sanc_invoke double_x();
;

Omniversal_Providence genus Point:
    Omniversal_Providence establish origin_integer32 x;
    Omniversal_Providence establish origin_integer32 y;
    Omniversal_Providence invoke double_x(self: Point) -> origin_integer32:
        deliverance self.x + self.x;
    ;
;

Omniversal_Providence invoke main():
    establish Point p = Point(2, 3);
    revelation(p.x);
    revelation(p.double_x());
;
```

Kết quả: ```
2
4
```

## 5. Quy tắc quan trọng

| Không được | Phải dùng |
|-----------|-----------|
| `verdict (x > 0):` | `verdict x > 0:` |
| `endure (i < 10):` | `endure i < 10:` |
| Từ khóa không có trong `Genesis:` | Khai báo, ví dụ `verdict;` trong `Genesis:` |
| Hàm không có phạm vi | `Omniversal_Providence invoke ...` |
| `and`, `or`, `not` | `conjunction`, `alternity`, `antithesis` |
| Thiếu header `#Beginning_Eden` | Thêm vào line 2 |
| `x++;` | `x = x + 1;` |
| `x += 1;` | `x = x + 1;` |
| Thiếu `;` ở cuối block | `;` bắt buộc |

## 6. Extension

| File | Trạng thái |
|------|---------|
| `.veldanava` | Ngôn ngữ chính, được hỗ trợ đầy đủ. |
| `.veldora`, `.velzard`, `.velgrynd` | Chưa dùng được với file Veldanava. Đây là các ngôn ngữ khác, có trình biên dịch riêng. |

Chạy file Veldanava bằng `./build/velrun <file>.veldanava` hoặc `./build/veldanc <file>.veldanava`.

## 7. Limitations (alpha)

- Typechecker còn đơn giản
- Class/struct backend chưa hoàn thiện
- Ownership checker chưa hoạt động
- Chưa có `switch`, bitwise operators, `++`/`--`
- Module system (`Incorporate`) chỉ là stub

→ Dùng để học/ngắm nghía thôi, chưa nên dùng cho project lớn.
