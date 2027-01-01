# Từ khóa Veldanava: tài liệu đầy đủ

Tài liệu này giải thích **mọi từ khóa** của Veldanava: từ khóa đó làm gì, viết thế nào,
và khi viết sai thì compiler báo gì. Mọi ví dụ trong đây đã được chạy thử bằng
`veldanc` (chạy trực tiếp hoặc `--native`).

Đọc theo thứ tự:

1. [Cấu trúc một file](#1-cấu-trúc-một-file)
2. [Khai báo từ khóa: khối `Genesis:`](#2-khai-báo-từ-khóa-khối-genesis)
3. [Ký hiệu namespace `<->`](#3-ký-hiệu-namespace---)
4. [Rẽ nhánh và vòng lặp](#4-rẽ-nhánh-và-vòng-lặp)
5. [Khai báo biến và hàm](#5-khai-báo-biến-và-hàm)
6. [Kiểu dữ liệu](#6-kiểu-dữ-liệu)
7. [Toán tử](#7-toán-tử)
8. [Sanction: cấp phép dùng](#8-sanction-cấp-phép-dùng)
9. [Class, struct, con trỏ, tham chiếu](#9-class-struct-con-trỏ-tham-chiếu)
10. [Option và Result](#10-option-và-result)
11. [Module: Incorporate, realm, proclaim](#11-module-incorporate-realm-proclaim)
12. [Hàm dựng sẵn (builtin)](#12-hàm-dựng-sẵn-builtin)
13. [Đổi tên so với bản cũ](#13-đổi-tên-so-với-bản-cũ)
14. [Giới hạn của native](#14-giới-hạn-của-native)
15. [Lỗi thường gặp](#15-lỗi-thường-gặp)
16. [Bảng tra nhanh](#16-bảng-tra-nhanh)

---

## 1. Cấu trúc một file

Mỗi file `.veldanava` bắt đầu bằng hai dòng cổng:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden
```

| Từ khóa | Nghĩa |
|---|---|
| `#Pre_Descent` | Cổng thứ nhất. Mở đầu dòng cổng. |
| `Primordial_Regalia` | **Bắt buộc**, viết ngay sau `#Pre_Descent` để bật **chế độ thần (god mode)**. `#Pre_Descent` không kèm nó bị báo lỗi. Không có god mode thì không dùng được `#Beginning_Eden` hay `@star_king`. |
| `#Beginning_Eden` | Cổng thứ hai. Cần god mode trước. Bật các tính năng nền, ví dụ `@dragonoid` và `Initialize_Heaven`. |

Sau hai dòng cổng, một file thường có các khối sau, theo thứ tự này:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Incorporate math;                  // nhập module (mục 11)

Sanction:                          // cấp phép dùng hàm, toán tử (mục 8)
    revelation();
    unification;
    Omniversal_Providence;
;

Genesis:               
    invoke;
    verdict;
;

Omniversal_Providence invoke main():             // hàm chính
    revelation(1 + 2);
;
```

Lưu ý: `Incorporate` và `Sanction:` phải đứng **trước** mọi khai báo hàm, class hay struct.

---

## 2. Khai báo từ khóa: khối `Genesis:`

Không còn tiền tố `genesis`. Từ khóa viết trần, nhưng **mỗi từ khóa dùng trong file phải được khai báo tường minh** trong khối `Genesis:`. Thiếu khai báo thì báo lỗi `keyword '…' chưa được khai báo: thêm '…;' vào khối Genesis:`.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
;

Sanction:
    origin_integer32;
    Omniversal_Providence;
    revelation();
    establish;
;

Omniversal_Providence invoke main():
    establish origin_integer32 x = 1;
    revelation(x);
;
```

`Genesis:` và `Sanction:` đứng sau `Incorporate` và trước mọi khai báo hàm, class hay struct. Thứ tự giữa hai khối không quan trọng.

Ngoại lệ duy nhất: **`@star_king`** (chế độ tối cao, cần `#Pre_Descent Primordial_Regalia`) miễn khai báo `Genesis:`, mọi từ khóa được dùng trực tiếp. Chỉ dùng khi thật cần, ví dụ cho `Initialize_Heaven`. Các ví dụ khác trong tài liệu khai báo `Genesis:` tường minh.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Sanction:
    revelation();
    establish;
    origin_integer32;
    Omniversal_Providence;
;

@star_king

Omniversal_Providence invoke main():
    establish origin_integer32 x = 1;
    revelation(x);
;
```

---

## 3. Ký hiệu namespace `<->`

Bản cũ dùng `::`. Từ nay chỉ dùng **`<->`** để gọi hàm trong một module hoặc realm:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
    invoke;
;

Incorporate chain;
Incorporate math;
Incorporate origin_integer;

Sanction:
    establish;
    inscription;
    Omniversal_Providence;
    revelation();
    chain<->cardinality();
    math<->max();
    origin_integer<->to_inscription();
;

Omniversal_Providence invoke main():
    establish inscription s = "abcd";
    revelation(chain<->cardinality(s));              // 4
    revelation(math<->max(3, 7));                    // 7
    revelation(origin_integer<->to_inscription(42)); // 42
;
```

- `->` (mũi tên) vẫn dùng để chỉ kiểu trả về: `invoke f(x: origin_integer32) -> origin_integer32`.
- `::` không còn là token hợp lệ. Viết `::` sẽ bị lỗi cú pháp.

---

## 4. Rẽ nhánh và vòng lặp

### `verdict`, `nextlaw`, `otherwise`: rẽ nhánh

| Từ khóa | Nghĩa |
|---|---|
| `verdict cond:` | Nhánh đầu tiên: nếu `cond` đúng thì chạy khối này. |
| `nextlaw cond:` | Nhánh tiếp theo, chỉ xét khi các nhánh trước không đúng. Có thể viết nhiều lần. |
| `otherwise:` | Nhánh cuối, chạy khi mọi nhánh trên không đúng. Không có điều kiện. |

**Quy tắc quan trọng:** mỗi nhánh (`verdict`, `nextlaw`, `otherwise`) phải kết thúc bằng `;` đặt **cùng thụt lề với dòng tiêu đề**.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    verdict;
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
    establish origin_integer32 grade = 85;
    verdict grade >= 90:
        revelation("A");
    ;
    nextlaw grade >= 70:
        revelation("B");                // in B
    ;
    otherwise:
        revelation("C");
    ;
;
```

### `endure`: lặp khi còn đúng

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    endure;
    establish;
    invoke;
;

Sanction:
    revelation();
    unification;
    establish;
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    establish origin_integer32 i = 0;
    endure i < 10:
        i += 1;
    ;
    revelation(i);                      // 10
;
```

Điều kiện được kiểm tra trước mỗi vòng. Nếu điều kiện sai ngay từ đầu, thân vòng không chạy lần nào.

### `traverse` … `belong` … `domain_span`: lặp qua dãy số

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    traverse;
    establish;
    invoke;
;

Sanction:
    revelation();
    unification;
    domain_span();
    establish;
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    establish origin_integer32 total = 0;
    traverse i belong domain_span(5):
        total += i;        // i chạy 0, 1, 2, 3, 4
    ;
    revelation(total);     // 10
;
```

- `domain_span(n)` tạo dãy `0 .. n-1`; `domain_span(lo, hi)` tạo dãy `lo .. hi-1` (rỗng nếu `lo >= hi`). Đây là builtin (mục 12).
- `traverse x belong arr` lặp qua mảng `array[origin_integer32]`: `x` nhận giá trị từng phần tử theo thứ tự chỉ số, tương đương `for x in arr`. Mảng có thể là biến cục bộ, tham số mảng, mảng trả về từ hàm hoặc mảng toàn cục. Chưa hỗ trợ mảng `array[origin_integer64]` khi biên dịch native.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    traverse;
    belong;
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
    establish origin_integer32[] a = [4, 5, 6];
    traverse x belong a:
        revelation(x);     // 4, 5, 6
    ;
;
```

### `absolute_severance`: thoát vòng lặp ngay

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    verdict;
    traverse;
;

Sanction:
    domain_span();
;

traverse i belong domain_span(10):
    verdict i == 4:
        absolute_severance;     // dừng vòng lặp khi i == 4
    ;
;
```

### `cycle_shift`: bỏ qua phần còn lại của vòng hiện tại

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    verdict;
    traverse;
    establish;
    invoke;
;

Sanction:
    revelation();
    unification;
    domain_span();
    establish;
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    establish origin_integer32 total = 0;
    traverse i belong domain_span(5):
        verdict i == 2:
            cycle_shift;            // bỏ qua i == 2, tiếp tục i == 3
        ;
        total += i;
    ;
    revelation(total);     // 0 + 1 + 3 + 4 = 8
;
```

Cả `absolute_severance` và `cycle_shift` chỉ có nghĩa bên trong `endure` hoặc `traverse`.

### `fate`, `fatebound`, `baseline`: chọn theo giá trị

Dùng khi một biến có nhiều giá trị cần xử lý riêng:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    fate;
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
    establish origin_integer32 code = 2;
    fate code:
        fatebound 1:
            revelation(10);
        ;
        fatebound 2:
            revelation(20);           // in 20
        ;
        baseline:                    // mọi giá trị còn lại
            revelation(30);
        ;
    ;
;
```

- `fatebound <giá trị>:` là một trường hợp, kết thúc bằng `;`.
- `baseline:` là trường hợp mặc định, kết thúc bằng `;`.
- Trường hợp đã khớp thì không chạy trường hợp sau nữa.

---

## 5. Khai báo biến và hàm

### `establish`: biến có thể gán lại

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
;

Sanction:
    unification;
    establish;
    origin_integer32;
;

establish origin_integer32 total = 0;
total += 5;             // được phép: biến có thể gán lại
```

### `immutable`: hằng, không gán lại

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    immutable;
;

Sanction:
    immutable;
    origin_integer32;
;

immutable origin_integer32 limit = 3;
// limit = 4;   // lỗi: Cannot assign to const variable 'limit' (bỏ dấu // để thử)
```

### `vessel_of_creation`: khai báo biến có thể gán lại, viết theo cú pháp khác

Cú pháp giống `establish`. Dùng khi muốn viết tường minh rằng biến sẽ thay đổi:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    vessel_of_creation;
;

Sanction:
    unification;
    vessel_of_creation;
    origin_integer32;
;

vessel_of_creation origin_integer32 v = 1;
v = v + 8;              // v == 9
```

### `invoke`: khai báo hàm

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    deliverance;
    invoke;
;

Sanction:
    unification;
    Sanc_invoke add();
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke add(a: origin_integer32, b: origin_integer32) -> origin_integer32:
    deliverance a + b;
;
```

- Tham số viết `tên: kiểu`.
- Có `-> kiểu` nếu hàm trả về giá trị. Không có `->` thì hàm không trả về gì.
- Hàm `main` có thể không có tham số. Nếu `main` khai báo `-> origin_integer32`, giá trị trả về trở thành mã thoát của chương trình (lấy 8 bit thấp).

### `deliverance`: trả về giá trị

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    deliverance;
    invoke;
;

Sanction:
    unification;
    Sanc_invoke add();
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke add(a: origin_integer32, b: origin_integer32) -> origin_integer32:
    deliverance a + b;      // trả về a + b và thoát khỏi hàm
;
```

### `Sanc_invoke`: cấp phép cho hàm do bạn viết

Mọi hàm (và method) do bạn viết phải được liệt kê trong `Sanction:` bằng `Sanc_invoke`. Thiếu dòng này sẽ có lỗi `SANCTION ERROR`.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Sanction:
    revelation();
    Sanc_invoke add();
;
```

Ngoại lệ: hàm `main` không cần cấp phép.

### `Initialize_Heaven`: dừng chương trình, giữ giá trị `@dragonoid`

Lệnh này cần **đủ bốn điều kiện**: `#Beginning_Eden`, chế độ sovereign (`@star_king`), ít nhất một biến `@dragonoid` được khai báo trước đó, và `Initialize_Heaven;` trong `Sanction:` (không khai báo trong `Genesis:`; `Primordial_Actuation` không cấp phép ngầm nó). Khi chạy, nó in thông báo rồi dừng chương trình với mã 0:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

@star_king

Sanction:
    Omniversal_Providence;
    Existential_Archetype;
    Initialize_Heaven;
    revelation();
    establish;
;

Omniversal_Providence invoke main():
    @dragonoid establish origin_integer32 lives = 3;
    revelation(1);
    Initialize_Heaven;          // in "[Initialize_Heaven] Runtime reset complete ..." rồi dừng
    revelation(2);              // dòng này không chạy
;
```

### `@dragonoid`: đánh dấu biến "bền"

Đặt trước khai báo biến để đánh dấu biến cần giữ giá trị khi `Initialize_Heaven` chạy. Cần `#Beginning_Eden`.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
;

Sanction:
    establish;
    origin_integer32;
;

@dragonoid establish origin_integer32 persistent = 0;
```

Thông báo của `Initialize_Heaven` ghi "dragonoid values preserved". Vì chương trình dừng ngay sau đó, ý nghĩa thực tế là giá trị được ghi nhận lúc dừng.

---

## 6. Kiểu dữ liệu

| Kiểu | Nghĩa | Ví dụ |
|---|---|---|
| `origin_integer32` | số nguyên 32 bit có dấu | `origin_integer32 n = 5;` |
| `origin_integer64` | số nguyên 64 bit có dấu | `origin_integer64 big = 5000000000;` |
| `origin_unsigned32` | số nguyên 32 bit không dấu | `origin_unsigned32 u = 7;` |
| `origin_unsigned64` | số nguyên 64 bit không dấu | `origin_unsigned64 u = 7;` |
| `astral_float32` | số thực 32 bit | khai báo kiểu số thực; native: `+ - * /`, so sánh, phủ định, in bằng `revelation` với 6 chữ số thập phân |
| `astral_float64` | số thực 64 bit | khai báo kiểu số thực (mặc định của literal như `1.5`); FFI không hỗ trợ |
| `judgment` | đúng/sai | `judgment ok = veracious;` |
| `veracious` | giá trị đúng (kiểu `judgment`) | |
| `fallacious` | giá trị sai (kiểu `judgment`) | |
| `inscription` | chuỗi ký tự | `inscription s = "xin chao";` |
| `rune` | một ký tự | `rune c = 'A';` |
| `nihility` | "không có giá trị", dùng làm kiểu trả về | `invoke say(c: rune) -> nihility:` |
| `origin_integer32[]` | mảng số nguyên 32 bit | `origin_integer32[] a = [1, 2, 3];` |
| `spatial_link_core_to T` | con trỏ tới kiểu `T` | xem mục 9 |
| `bond T` | tham chiếu tới kiểu `T` | xem mục 9 |
| `uncertainty<T>` | có thể có hoặc không có giá trị `T` | xem mục 10 |
| `causality<T, E>` | thành công `T` hoặc thất bại `E` | xem mục 10 |

Ghi chú:

- `inscription` là **kiểu** chuỗi. Đây không phải tên module. Module chuỗi tên là `chain` (mục 11, 13).
- `rune` là kiểu ký tự. Bản cũ gọi là `char`.
- `nihility` là kiểu "không có giá trị". Bản cũ gọi là `void`. Hàm rỗng `void()` của Option (mục 10) là một hàm, không phải kiểu.
- `veracious` và `fallacious` là hai giá trị, không phải từ khóa điều khiển.
- Kiểu số không ghi `int` hay `i32`. Luôn dùng tên đầy đủ: `origin_integer32`.

---

## 7. Toán tử

### Toán tử số học, bit và so sánh

- Phép số học và bit (`+ - * / %`, `& | ^ << >>`) viết như ngôn ngữ C, nhưng **phải khai báo trong `Sanction:`** theo bảng ở mục 8. Dùng mà thiếu khai báo sẽ có `SANCTION ERROR`.
- Phép so sánh (`== != < > <= >=`) **không cần khai báo**.

### Toán tử logic: viết bằng từ

| Từ khóa | Nghĩa | Ví dụ |
|---|---|---|
| `conjunction` | và (cả hai đều đúng) | `a conjunction b` |
| `alternity` | hoặc (ít nhất một đúng) | `a alternity b` |
| `antithesis` | phủ định (đảo đúng/sai) | `antithesis b` |

Toán tử logic không cần khai báo trong `Sanction:`.

---

## 8. Sanction: cấp phép dùng

`Sanction:` là danh sách những gì file được dùng: hàm dựng sẵn, toán tử, hàm và kiểu do bạn viết. Mỗi mục kết thúc bằng `;`.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Sanction:
    revelation();          // cho phép hàm dựng sẵn revelation(...)
    unification;           // cho phép phép cộng +
    Sanc_invoke add();       // cho phép hàm do bạn viết tên add
    Sanc_genus Box();        // cho phép class Box
    Sanc_composaggregate Pt();   // cho phép struct Pt
;
```

### Bảng toán tử khai trong `Sanction:`

| Từ khóa | Toán tử | Nghĩa |
|---|---|---|
| `unification` | `+` | cộng |
| `separation` | `-` | trừ |
| `amplification` | `*` | nhân |
| `fragmentation` | `/` | chia |
| `modulusesidue` | `%` | chia lấy dư |
| `metatron_and` | `&` | AND bit |
| `uriel_or` | `\|` | OR bit |
| `sariel_xor` | `^` | XOR bit |
| `celestial_shift` | `<<` | dịch trái |
| `inverse_shift` | `>>` | dịch phải |

### Bảng từ khóa cấp phép khai báo

| Từ khóa | Cấp phép cho |
|---|---|
| `Sanc_invoke <tên>();` | hàm hoặc method do bạn viết |
| `Sanc_genus <tên>();` | class (`genus`) |
| `Sanc_composaggregate <tên>();` | struct (`composaggregate`) |

Quy tắc:

- Dạng bắt buộc là `Sanc_<loại> <tên>();`: tên và ngoặc viết liền nhau, không tách. Dạng `Sanc_<loại> <tên>;` là lỗi cú pháp (`PARSE ERROR`).
- Dùng toán tử hoặc hàm không được cấp phép → `SANCTION ERROR`.
- Khai báo hàm, class hoặc struct mà thiếu dòng `Sanc_*` tương ứng → lỗi ngay tại khai báo.
- **Method** được tính là hàm: cần `Sanc_invoke <tên method>();`. Method phải có `self` làm tham số đầu tiên:

  ```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    deliverance;
    invoke;
    establish;
    genus;
;

Sanction:
    establish;
    origin_integer32;
    Omniversal_Providence;
    revelation();
    Sanc_genus Box();
    Sanc_invoke get();
;

Omniversal_Providence genus Box:
    Omniversal_Providence establish origin_integer32 v;
    Omniversal_Providence invoke get(self: Box) -> origin_integer32:
        deliverance self.v;
    ;
;
```

  Với class `Box` ở trên, cần `Sanc_genus Box();` và `Sanc_invoke get();`.

- Hàm, class và struct không được khai báo bên trong `realm` (mục 11), vì tên trong realm (dạng `ns<->f`) không khớp với mục `Sanc_*` nào.

---

## 9. Class, struct, con trỏ, tham chiếu

### `genus`: class

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    deliverance;
    invoke;
    establish;
    genus;
;

Sanction:
    unification;
    establish;
    origin_integer32;
    Omniversal_Providence;
    revelation();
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
    revelation(p.double_x());   // 4
;
```

- Trường của class khai báo bằng `establish`.
- Tạo đối tượng: `Point(2, 3)`, truyền giá trị các trường theo thứ tự.
- Gọi method: `p.double_x()`.

### `composaggregate`: struct

Viết giống class nhưng chỉ có trường, không có method:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    composaggregate;
;

Sanction:
    unification;
    establish;
    origin_integer32;
    Omniversal_Providence;
    revelation();
    Sanc_composaggregate Pair();
;

Omniversal_Providence composaggregate Pair:
    Omniversal_Providence establish origin_integer32 left;
    Omniversal_Providence establish origin_integer32 right;
;

Omniversal_Providence invoke main():
    establish Pair p = Pair(1, 2);
    revelation(p.left + p.right);   // 3
;
```

Cần `Sanc_composaggregate Pair();` trong `Sanction:`.

Trường có thể là con trỏ `spatial_link_core_to T` (native: 16 byte, gồm địa chỉ và mô tả vùng). Với lớp có trường con trỏ, ownership theo dõi từng trường như biến `biến.trường`:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    composaggregate;
    spatial_link_core_to;
;

Sanction:
    Omniversal_Providence;
    establish;
    origin_integer32;
    revelation();
    bare_genesis();
    primordial_release();
    Sanc_composaggregate Holder();
;

Omniversal_Providence composaggregate Holder:
    Omniversal_Providence establish spatial_link_core_to origin_integer32 p;
    Omniversal_Providence establish origin_integer32 n;
;

Omniversal_Providence invoke main():
    establish spatial_link_core_to origin_integer32 q = bare_genesis(16);
    establish Holder h = Holder(q, 41);   // q được chuyển quyền vào h.p
    revelation(h.n);
    primordial_release(h.p);              // giải phóng h.p; không được free lần hai
;
```

Struct có trường con trỏ không được sao chép nguyên giá trị: `g = h`, `f(h)` hoặc `establish Holder g = h;` đều là lỗi ownership, vì sẽ nhân đôi quyền sở hữu các trường con trỏ.

### `spatial_link_core_to`: con trỏ

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
;

Sanction:
    revelation();
    establish;
    origin_integer32;
;

establish origin_integer32 x = 11;
establish spatial_link_core_to origin_integer32 p = &x;   // p trỏ tới x
revelation(*p);                                           // 11
*p = 13;                                                  // ghi qua con trỏ
```

- `&x` lấy địa chỉ.
- `*p` đọc hoặc ghi giá trị mà con trỏ trỏ tới.

### `bond`: tham chiếu

`bond` là tham chiếu: tên khác của cùng một biến, dùng cú pháp không cần `*`.

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
;

Sanction:
    revelation();
    establish;
    origin_integer32;
;

establish origin_integer32 x = 1;
establish bond origin_integer32 r = &x;
revelation(r);          // 1
```

Ghi chú: đọc qua `bond` được phép. Ghi qua `bond` bị trình kiểm tra sở hữu từ chối (`Cannot dereference immutable reference as mutable`). Nếu cần ghi qua địa chỉ, dùng `spatial_link_core_to` như ví dụ trên.

Các ví dụ trong mục này chạy đúng. Native chỉ build được khi có hàm `main` (xem mục 14).

---

## 10. Option và Result

Hai kiểu bọc giá trị để buộc bạn xử lý cả trường hợp "không có" hoặc "lỗi":

### `uncertainty<T>`: có thể không có giá trị

| Hàm | Nghĩa |
|---|---|
| `existent(x)` | tạo giá trị có sẵn `x` |
| `void()` | tạo giá trị không có gì |
| `has_essence(o)` | `veracious` nếu có giá trị |
| `is_void(o)` | `veracious` nếu không có giá trị |
| `unseal(o)` | lấy giá trị (lỗi nếu không có) |
| `fallback_extract(o, d)` | lấy giá trị, nếu không có thì dùng `d` |

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
;

Sanction:
    fallback_extract();
    revelation();
    void();
    establish;
    origin_integer32;
;

establish uncertainty<origin_integer32> n = void();
revelation(fallback_extract(n, 99));     // 99
```

### `causality<T, E>`: thành công hoặc thất bại

| Hàm | Nghĩa |
|---|---|
| `fulfilled(v)` | tạo kết quả thành công |
| `breached(e)` | tạo kết quả thất bại |
| `is_breached(r)` | `veracious` nếu thất bại |
| `unseal_virtue(r)` | lấy giá trị thành công |
| `unseal_error(r)` | lấy giá trị lỗi |

### `recognition`: khớp mẫu

`recognition` đọc giá trị kiểu Option hoặc Result và chạy đúng một nhánh:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    recognition;
    establish;
;

Sanction:
    revelation();
    breached();
    establish;
    origin_integer32;
;

establish causality<origin_integer32, origin_integer32> r = breached(3);
recognition r:
    fulfilled(ok):
        revelation(ok);
    ;
    breached(err):
        revelation(err);      // in 3
    ;
;
```

- Với `uncertainty<T>` dùng nhánh `existent(v):` và `baseline:`.
- `baseline:` là nhánh còn lại, nên có thể bỏ qua một trường hợp.
- Mỗi nhánh kết thúc bằng `;`.

---

## 11. Module: Incorporate, realm, proclaim

### `Incorporate`: nhập module

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Incorporate math;                              // nhập mọi hàm của math
Incorporate math sanctioned_only abs, max;     // chỉ nhập hai hàm này
```

- Hàm của module gọi bằng `<->`: `math<->max(a, b)`.
- Với `sanctioned_only`, gọi hàm không liệt kê sẽ lỗi: `call to 'math<->min' rejected`.
- Module được tìm ở `modules/<tên>.veldanava` **tính từ thư mục làm việc hiện tại**. Vì vậy hãy chạy `veldanc` từ gốc repo. Chạy từ thư mục khác sẽ không nạp được module.

### Module có sẵn

| Module | File | Hàm |
|---|---|---|
| `math` | `modules/math.veldanava` | `abs`, `min`, `max`, `floor`, `ceil`, `sqrt`, `pow`, `sin`, `cos`, `tan` |
| `chain` | `modules/chain.veldanava` | `rune_at`, `rune_from`, `cardinality`, `concordance`, `fragment`, `rune_fusion`, `seek_rune` |
| `origin_integer` | `modules/origin_integer.veldanava` | `to_inscription` |
| `revelation` | `modules/revelation.veldanava` | `receive_line`, `read_archive`, `inscribe_archive`, `inscribe_bytes`, `inscribe_heap` |
| `float_text` | `modules/float_text.veldanava` | `reveal_exact` (f64), `reveal_exact32` (f32): in số thực dạng ngắn nhất đọc lại đúng từng bit |
| `compact_heap` | `modules/compact_heap.veldanava` | `arena_init`, `reserve`, `release`, `write`, `read`, `length`, `compact`, `largest_gap`, `faults`: arena cấp phát theo handle, có dồn mảnh (compaction) |

- `float_text<->reveal_exact(x)` (`astral_float64`) và `float_text<->reveal_exact32(x)` (`astral_float32`): in số thực dạng ngắn nhất mà đọc lại đúng từng bit (kiểu Ryu; thuật toán Burger–Dybvig với bignum viết bằng Veldanava, cùng một nguồn cho C++ và tự host). Định dạng như Java `Double.toString`: trong khoảng 10^-3 <= |x| < 10^7 in thập phân (luôn có ít nhất một chữ số sau dấu chấm, ví dụ `0.1`, `1.0E22`, `5.0E-324`), ngoài khoảng đó in `d.dddE±n`. Hòa chính xác chọn chữ số chẵn. `-0.0` in `-0.0`; `nan`, `inf`, `-inf` in chữ. Khác `revelation` (cố định 6 chữ số): dùng khi cần khôi phục đúng giá trị. Ca kiểm: `tests/native/float_exact_print` (kết quả đối chiếu với `repr` của Python). Ngoài repo đã đối chiếu thêm khoảng 24 000 giá trị ngẫu nhiên (f64 và f32, gồm số dưới chuẩn) với kết quả khớp hoàn toàn.

Ví dụ:

```veldanava
Incorporate float_text;

Sanction:
    astral_float64;
    establish;
    Sanc_invoke float_text<->reveal_exact();
    unification;
;

Omniversal_Providence invoke main():
    float_text<->reveal_exact(0.1 + 0.2);   // 0.30000000000000004
;
```

- `compact_heap`: arena trên một khối `bare_genesis`, cấp phát theo **handle** (chỉ số), không theo con trỏ thô. Vì mọi truy cập đi qua handle và địa chỉ được tính lại khi đọc/ghi, `compact_heap<->compact(a)` có thể dời các khối và dồn chúng về đầu vùng dữ liệu mà không làm hỏng dữ liệu của người dùng. `reserve(a, n)` trả về handle (>= 0), hoặc -1 nếu hết handle hoặc hết chỗ (đã thử dồn mảnh trước khi bỏ cuộc). Đọc/ghi sai (handle hoặc chỉ số không hợp lệ, handle đã giải phóng) không dừng chương trình: tăng `faults`, đọc trả 0 và ghi bị bỏ qua. Giới hạn: con trỏ thô từ `bare_genesis` trực tiếp không được dời (mã người dùng có thể giữ địa chỉ đó), nên chỉ khối cấp qua `reserve` được dồn. Người gọi cấp khối bằng `bare_genesis(cells * 4)`, gọi `arena_init(a, cells, handles)` và tự `primordial_release(a)` khi xong (kết quả hàm trong module chưa được coi là con trỏ sở hữu, nên không thể giải phóng trực tiếp). Ca kiểm: `tests/native/compact_heap_ok`.

- `chain<->rune_from(code)`: trả về chuỗi `inscription` đúng một byte, lấy 8 bit thấp của `code` (ví dụ `chain<->rune_from(225)` là byte `0xE1`). Dùng để in byte thô, ví dụ một phần chuỗi UTF-8.

Ví dụ:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
    invoke;
;

Incorporate chain;
Incorporate origin_integer;

Sanction:
    establish;
    inscription;
    Omniversal_Providence;
    revelation();
    chain<->cardinality();
    origin_integer<->to_inscription();
;

Omniversal_Providence invoke main():
    establish inscription s = "abcd";
    revelation(chain<->cardinality(s));               // 4
    revelation(origin_integer<->to_inscription(42));  // 42
;
```

### `realm`: nhóm hàm trong module

Trong file module, `realm <tên>:` gom các hàm của một module. Hàm công khai khai báo bằng `proclaim`:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    deliverance;
;

Sanction:
    Sanc_invoke origin_integer<->to_inscription();
    Existential_Archetype;
    Omniversal_Providence;
;

realm origin_integer:
    Omniversal_Providence proclaim invoke to_inscription(x: origin_integer32) -> inscription:
        deliverance 0;
    ;
;
```

Ghi chú: thân hàm trong module thường là một khai báo "chữ ký" (ví dụ `deliverance 0;`). Phần thật được cài đặt trong trình biên dịch và backend native.

### `foreign`: khai báo hàm bên ngoài

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    establish;
    invoke;
    foreign;
;

Sanction:
    Existential_Archetype;
    Omniversal_Providence;
    revelation();
    unification;
    Sanc_invoke labs();
    establish;
;

Omniversal_Providence foreign invoke labs(v: origin_integer32) -> origin_integer32;

Omniversal_Providence invoke main():
    establish origin_integer32 a = labs(-7);
    revelation(a);
    revelation(labs(3) + labs(-4));
;
```

FFI chỉ hỗ trợ các kiểu: `origin_integer32`, `origin_integer64`, `origin_unsigned32`, `origin_unsigned64`, `judgment`. Dùng kiểu khác sẽ báo lỗi `foreign '…': parameter '…' has type …; FFI supports only …`.

Khai báo DLL: thêm chuỗi tên thư viện ngay sau `foreign`, ví dụ `Omniversal_Providence foreign "libc.so.6" invoke labs(v: origin_integer32) -> origin_integer32;`. Không có chuỗi thì dùng bảng mặc định như trước. Chuỗi rỗng `""` báo lỗi cú pháp. Trên Linux, thư viện khai báo được thêm vào DT_NEEDED sau `libc.so.6` và `libm.so.6` (không trùng lặp). Kiểm: `tests/native_ffi/ffi_dll_syntax`, `tests/native_ffi/ffi_outside_table`.

Trên Windows x64, `foreign` không khai báo DLL chỉ dùng được cho hàm trong bảng nội bộ: `abs`, `labs`, `llabs`, `putchar`, `rand`, `srand`, `fflush`, `getpid` (là `_getpid` trong ucrtbase.dll), `htonl` (ws2_32.dll), `setsockopt` (ws2_32.dll). Hàm khác báo `foreign '…' chưa có trong bảng FFI của Windows (… hoặc khai báo DLL: foreign "tên.dll")`. Với `foreign "tên.dll"`, hàm được import trực tiếp từ DLL đó trong PE (ví dụ `foreign "ucrtbase.dll" invoke toupper(...)`, `foreign "msvcrt.dll" invoke tolower(...)`; `tests/native_ffi_windows/ffi_win_outside_table`, `ffi_win_dll_syntax`).

Ép kiểu số (dựng sẵn, không cần khai báo): `to_float64(x)` và `to_float32(x)` nhận số nguyên `origin_integer32` hoặc `origin_integer64`; `to_integer32(x)` và `to_integer64(x)` nhận `astral_float32` hoặc `astral_float64` và cắt về 0. Nếu số thực là NaN hoặc ngoài dải đích, chương trình báo lỗi lúc chạy. Gán trực tiếp giữa số thực và số nguyên vẫn bị từ chối, chỉ dùng các hàm trên.

Trên Windows, `putchar` và các hàm stdio khác của CRT đi qua chế độ text của CRT: byte `10` ra thành `\r\n`, như C. `revelation` ghi thẳng `\n`. Cùng một chương trình in khác nhau ở ký tự xuống dòng khi gọi `putchar(10)`.

---

## 12. Hàm dựng sẵn (builtin)

Hàm dựng sẵn không cần `Incorporate`, nhưng **bắt buộc** phải cấp phép trong `Sanction:` bằng `tên();` trước khi dùng (ví dụ `revelation();`). Không khai báo trong `Genesis:` vì không phải từ khóa. Điều này áp dụng cả khi gọi đủ tên module, như `chain<->rune_fusion();`.

| Hàm | Nghĩa |
|---|---|
| `revelation(a, b, ...)` | in các giá trị, mỗi giá trị một dòng |
| `domain_span(n)` / `domain_span(lo, hi)` | dãy `0 .. n-1` hoặc `lo .. hi-1`, dùng với `traverse` |
| `cardinality(a)` | độ dài của **mảng** (chuỗi dùng `chain<->cardinality`) |
| `invocation_count()` | số tham số dòng lệnh (sau `--`). Cần `invocation_count();` trong `Sanction:` |
| `invocation_arguments(i)` | tham số dòng lệnh thứ `i` (chuỗi rỗng nếu ngoài phạm vi). Cần `invocation_arguments();` trong `Sanction:` |
| `void()` | tạo `uncertainty` rỗng (mục 10) |

Các hàm Option/Result (`existent`, `fulfilled`, `breached`, `unseal`, ...) xem mục 10.

Chạy chương trình với tham số:

```bash
./build/veldanc program.veldanava -- alpha beta
```

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
;

Sanction:
    Omniversal_Providence;
    revelation();
    invocation_count();
    invocation_arguments();
;

Omniversal_Providence invoke main():
    revelation(invocation_count());          // 2 (khi chạy: ... -- alpha beta)
    revelation(invocation_arguments(0));     // alpha
;
```

Chạy: `./build/veldanc program.veldanava -- alpha beta` hoặc `./program alpha beta` (sau `--native -o program`).

---

## 13. Đổi tên so với bản cũ

Bản cũ dùng tên khác cho một số hàm và module. Bảng dưới đây là danh sách đã chốt. Tên cũ không còn dùng được và không có tên đồng nghĩa.

| Tên cũ | Tên mới |
|---|---|
| `char` (kiểu) | `rune` |
| `origin_integer32` | giữ nguyên |
| `string::char_at` | `chain<->rune_at` |
| `string::str_len` | `chain<->cardinality` |
| `string::substr` | `chain<->fragment` |
| `string::str_eq` | `chain<->concordance` |
| `string::str_concat` | `chain<->rune_fusion` |
| `string::index_of` | `chain<->seek_rune` |
| `string::int_to_str` | `origin_integer<->to_inscription` |
| `io::read_line` | `revelation<->receive_line` |
| `io::read_file` | `revelation<->read_archive` |
| `io::write_file` | `revelation<->inscribe_archive` |
| `io::write_bytes` | `revelation<->inscribe_bytes` |
| `argc` | `invocation_count()` |
| `argv` | `invocation_arguments(i)` |
| `::` (namespace) | `<->` |

Lưu ý:

- Tên **module** `string` không còn. Module chuỗi là `chain`. Kiểu chuỗi vẫn là `inscription`.
- `argc` và `argv` là hàm, không còn là biến. Gọi với `()` và chỉ số.

---

## 14. Giới hạn của native

Native là trình biên dịch sinh file chạy trực tiếp (`--native`). Đã kiểm chứng: class (`genus`), struct, con trỏ, `bond`, Option/Result, `recognition`, `fate`, mảng, `invocation_count`/`invocation_arguments` và các module `chain`, `origin_integer`, `math` (cả 10 hàm, gồm `math<->tan`) đều cho cùng kết quả khi chạy trực tiếp và với `--native`. Native chỉ biên dịch được chương trình có hàm `main`. Các chỗ chưa hỗ trợ:

- Kiểu `rune`. Thông báo: `kiểu 'rune' chưa được hỗ trợ khi biên dịch native (chỉ origin_integer32, origin_integer64, judgment, spatial_link_core_to origin_integer32)`.
- Literal cho kiểu không dấu (`origin_unsigned32 u = 7;`). Thông báo: `không gán được kiểu 'origin_integer32' cho 'u' kiểu 'origin_unsigned32'`.

Native sẽ báo lỗi rõ ràng thay vì sinh mã sai.

## 15. Lỗi thường gặp

| Thông báo | Nguyên nhân | Cách sửa |
|---|---|---|
| `keyword 'invoke' chưa được khai báo` | Từ khóa dùng trong file chưa có trong khối `Genesis:` | Thêm `invoke;` vào `Genesis:` (hoặc dùng `@star_king`) |
| `SANCTION ERROR ... add 'Sanc_invoke f();'` | Hàm do bạn viết chưa được cấp phép | Thêm `Sanc_invoke f();` vào `Sanction:` |
| `missing ';' to close this verdict branch` | Nhánh `verdict`, `nextlaw` hoặc `otherwise` thiếu `;` | Thêm `;` đúng thụt lề với dòng tiêu đề |
| `Method call on non-class type module<chain>` | Chưa `Incorporate chain;`, hoặc chạy trình biên dịch từ thư mục khác gốc repo | Thêm `Incorporate`, chạy từ gốc repo |
| `Cannot assign to const variable 'k'` | Gán lại biến `immutable` | Dùng `establish` nếu cần gán lại |
| `'x()' is a builtin operator, not a language keyword` | Liệt kê hàm dựng sẵn trong `Genesis:` | Chỉ liệt kê từ khóa, hàm dựng sẵn cấp phép trong `Sanction:` |
| `[NATIVE ERROR] kiểu 'rune' chưa được hỗ trợ` | Native chưa có kiểu này | Bỏ kiểu đó hoặc dùng kiểu được hỗ trợ |
| `Unknown identifier 'x'` | Dùng tên không khai báo, hoặc tên cũ đã đổi | Kiểm tra mục 13 |
| `PARSE ERROR ... unexpected ':'` khi viết `foo::bar()` | Dùng `::` đã bỏ | Viết `foo<->bar()` |
| `'Sanc_invoke f' thiếu '()'` | Viết `Sanc_invoke f;` không ngoặc | Viết `Sanc_invoke f();` (dạng có ngoặc là bắt buộc) |
| `'f' khai báo trùng trong Sanction` | Cùng một hàm hoặc toán tử được cấp phép hai lần | Xóa dòng trùng |
| `'#Beginning_Eden' cần chế độ thần` | Thiếu `#Pre_Descent` trước `#Beginning_Eden` | Viết `#Pre_Descent Primordial_Regalia` trước `#Beginning_Eden` |
| `'#Pre_Descent' thiếu 'Primordial_Regalia'` | `#Pre_Descent` không kèm `Primordial_Regalia` | Viết `#Pre_Descent Primordial_Regalia` (bắt buộc) |
| `'Initialize_Heaven' cần chế độ tối cao` | Dùng `Initialize_Heaven` khi chưa có `@star_king` | Thêm `@star_king` trước khai báo hàm |
| `'Initialize_Heaven' cần ít nhất một biến '@dragonoid'` | Dùng `Initialize_Heaven` khi chưa khai báo biến `@dragonoid` nào trước đó | Khai báo `@dragonoid establish ...` trước lệnh này |
| `'Initialize_Heaven' chưa được cấp phép` | Dùng `Initialize_Heaven` khi chưa có trong `Sanction:` | Thêm `Initialize_Heaven;` vào `Sanction:` |
| `function 'revelation' is not sanctioned; ... 'revelation();' (hàm dựng sẵn)` | Gọi hàm dựng sẵn khi chưa có trong `Sanction:` | Thêm `revelation();` vào `Sanction:` |

---

## 16. Bảng tra nhanh

**Từ khóa điều khiển**

| Từ khóa | Vai trò |
|---|---|
| `verdict` | nhánh đầu tiên |
| `nextlaw` | nhánh có điều kiện tiếp theo |
| `otherwise` | nhánh còn lại |
| `endure` | lặp khi còn đúng |
| `traverse` | lặp qua dãy số |
| `belong` | dùng trong `traverse` |
| `absolute_severance` | thoát vòng lặp |
| `cycle_shift` | bỏ qua vòng hiện tại |
| `fate` | chọn theo giá trị |
| `fatebound` | một trường hợp của `fate` |
| `baseline` | trường hợp mặc định |
| `recognition` | khớp mẫu Option/Result |
| `deliverance` | trả về giá trị |

**Khai báo**

| Từ khóa | Vai trò |
|---|---|
| `establish` | biến có thể gán lại |
| `immutable` | hằng |
| `vessel_of_creation` | biến có thể gán lại (cú pháp khác) |
| `invoke` | hàm |
| `genus` | class |
| `composaggregate` | struct |
| `Sanc_invoke` | cấp phép hàm |
| `Sanc_genus` | cấp phép class |
| `Sanc_composaggregate` | cấp phép struct |

**Kiểu và giá trị**

| Từ khóa | Vai trò |
|---|---|
| `origin_integer32`, `origin_integer64` | số nguyên có dấu |
| `origin_unsigned32`, `origin_unsigned64` | số nguyên không dấu |
| `astral_float32`, `astral_float64` | số thực |
| `judgment` | đúng/sai |
| `veracious`, `fallacious` | giá trị đúng, sai |
| `inscription` | chuỗi |
| `rune` | ký tự |
| `nihility` | không có giá trị (kiểu trả về) |
| `spatial_link_core_to` | con trỏ |
| `bond` | tham chiếu |
| `uncertainty<T>` | Option |
| `causality<T, E>` | Result |

**Toán tử logic**

| Từ khóa | Vai trò |
|---|---|
| `conjunction` | và |
| `alternity` | hoặc |
| `antithesis` | phủ định |

**Module, cổng, chế độ**

| Từ khóa | Vai trò |
|---|---|
| `#Pre_Descent Primordial_Regalia` | cổng, mở god mode |
| `#Beginning_Eden` | cổng thứ hai, bật tính năng nền |
| `Primordial_Regalia` | đi kèm cổng đầu |
| `Sanction:` | danh sách cấp phép |
| `Genesis:` | danh sách từ khóa viết trần |
| `@star_king` | chế độ tối cao |
| `@dragonoid` | biến bền |
| `Initialize_Heaven` | dừng chương trình |
| `Incorporate` | nhập module |
| `sanctioned_only` | nhập một phần hàm |
| `realm` | nhóm hàm trong module |
| `proclaim` | hàm công khai trong realm |
| `foreign` | hàm bên ngoài (FFI) |
| `genesis` | đã bỏ: không còn tiền tố, từ khóa viết trần và khai báo trong `Genesis:` |
