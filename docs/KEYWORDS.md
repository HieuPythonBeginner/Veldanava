# Từ khóa Veldanava: tài liệu đầy đủ

Tài liệu này giải thích **mọi từ khóa** của Veldanava: từ khóa đó làm gì, viết thế nào,
và khi viết sai thì compiler báo gì. Mọi ví dụ trong đây đã được chạy thử bằng
`veldanc` (cả VM lẫn native khi có ghi chú).

Đọc theo thứ tự:

1. [Cấu trúc một file](#1-cấu-trúc-một-file)
2. [Quy tắc tiền tố `genesis`](#2-quy-tắc-tiền-tố-genesis)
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
| `Primordial_Regalia` | Viết ngay sau `#Pre_Descent` để bật **chế độ thần (god mode)**. Không có god mode thì không dùng được `@star_king`. |
| `#Beginning_Eden` | Cổng thứ hai. Cần god mode trước. Bật các tính năng nền, ví dụ `@dragonoid` và `Initialize_Heaven`. |

Sau hai dòng cổng, một file thường có các khối sau, theo thứ tự này:

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Incorporate math;                  // nhập module (mục 11)

Sanction:                          // cấp phép dùng hàm, toán tử (mục 8)
    revelation();
    unification;
;

Genesis:                           // cho phép viết từ khóa không cần tiền tố (mục 2)
    invoke;
    verdict;
;

genesis invoke main():             // hàm chính
    genesis revelation(1 + 2);
;
```

Lưu ý: `Incorporate` và `Sanction:` phải đứng **trước** mọi khai báo hàm, class hay struct.

---

## 2. Quy tắc tiền tố `genesis`

Đây là quy tắc hay gây nhầm nhất. Có **hai tầng**:

**Tầng 1 (mặc định):** trong thân hàm, mỗi câu lệnh dùng từ khóa phải bắt đầu bằng `genesis`.

```veldanava
genesis invoke main():
    genesis establish origin_integer32 x = 1;
    genesis revelation(x);
;
```

**Tầng 2 (miễn tiền tố):** dùng một trong hai cách:

- **Khối `Genesis:`** liệt kê từ khóa được phép viết trần:
  ```veldanava
  Genesis:
      invoke;
      verdict;
      establish;
  ;
  ```
- **Chế độ tối cao (sovereign)**: ghi `@star_king` hoặc một dòng `genesis;` đứng riêng ở đầu file (sau cổng). Khi đó mọi từ khóa được viết trần.

  ```veldanava
  #Pre_Descent Primordial_Regalia
  #Beginning_Eden

  @star_king

  Sanction:
      revelation();
  ;

  invoke main():
      establish origin_integer32 x = 1;
      revelation(x);
  ;
  ```

`@star_king` chỉ dùng được khi có god mode (`#Pre_Descent Primordial_Regalia`).

File module (ví dụ `modules/chain.veldanava`) có thể viết trần. Trình nạp module tự thêm một khối `Genesis:` cho các từ khóa thường dùng nếu file module không có khối đó.

---

## 3. Ký hiệu namespace `<->`

Bản cũ dùng `::`. Từ nay chỉ dùng **`<->`** để gọi hàm trong một module hoặc realm:

```veldanava
chain<->cardinality(s)          // hàm cardinality trong module chain
math<->max(a, b)                // hàm max trong module math
origin_integer<->to_inscription(42)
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
genesis verdict grade >= 90:
    genesis revelation("A");
;
nextlaw grade >= 70:
    genesis revelation("B");
;
otherwise:
    genesis revelation("C");
;
```

### `endure`: lặp khi còn đúng

```veldanava
genesis endure i < 10:
    genesis i += 1;
;
```

Điều kiện được kiểm tra trước mỗi vòng. Nếu điều kiện sai ngay từ đầu, thân vòng không chạy lần nào.

### `traverse` … `belong` … `domain_span`: lặp qua dãy số

```veldanava
genesis traverse i belong domain_span(5):
    genesis total += i;        // i chạy 0, 1, 2, 3, 4
;
```

- `domain_span(n)` tạo dãy `0 .. n-1`. Đây là builtin (mục 12).

### `absolute_severance`: thoát vòng lặp ngay

```veldanava
genesis traverse i belong domain_span(10):
    genesis verdict i == 4:
        genesis absolute_severance;     // dừng vòng lặp khi i == 4
    ;
;
```

### `cycle_shift`: bỏ qua phần còn lại của vòng hiện tại

```veldanava
genesis traverse i belong domain_span(5):
    genesis verdict i == 2:
        genesis cycle_shift;            // bỏ qua i == 2, tiếp tục i == 3
    ;
    genesis total += i;
;
```

Cả `absolute_severance` và `cycle_shift` chỉ có nghĩa bên trong `endure` hoặc `traverse`.

### `fate`, `fatebound`, `baseline`: chọn theo giá trị

Dùng khi một biến có nhiều giá trị cần xử lý riêng:

```veldanava
genesis fate code:
    fatebound 1:
        genesis revelation(10);
    ;
    fatebound 2:
        genesis revelation(20);
    ;
    baseline:                    // mọi giá trị còn lại
        genesis revelation(30);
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
genesis establish origin_integer32 total = 0;
genesis total += 5;             // được phép: biến có thể gán lại
```

### `immutable`: hằng, không gán lại

```veldanava
genesis immutable origin_integer32 limit = 3;
genesis limit = 4;              // lỗi: Cannot assign to const variable 'limit'
```

### `vessel_of_creation`: khai báo biến có thể gán lại, viết theo cú pháp khác

Cú pháp giống `establish`. Dùng khi muốn viết tường minh rằng biến sẽ thay đổi:

```veldanava
genesis vessel_of_creation origin_integer32 v = 1;
genesis v = v + 8;              // v == 9
```

### `invoke`: khai báo hàm

```veldanava
genesis invoke add(a: origin_integer32, b: origin_integer32) -> origin_integer32:
    genesis deliverance a + b;
;
```

- Tham số viết `tên: kiểu`.
- Có `-> kiểu` nếu hàm trả về giá trị. Không có `->` thì hàm không trả về gì.
- Hàm `main` có thể không có tham số. Nếu `main` khai báo `-> origin_integer32`, giá trị trả về trở thành mã thoát của chương trình (lấy 8 bit thấp).

### `deliverance`: trả về giá trị

```veldanava
genesis deliverance a + b;      // trả về a + b và thoát khỏi hàm
```

### `Sanc_invoke`: cấp phép cho hàm do bạn viết

Mọi hàm (và method) do bạn viết phải được liệt kê trong `Sanction:` bằng `Sanc_invoke`. Thiếu dòng này sẽ có lỗi `SANCTION ERROR`.

```veldanava
Sanction:
    revelation();
    Sanc_invoke add();
;
```

Ngoại lệ: hàm `main` không cần cấp phép.

### `Initialize_Heaven`: dừng chương trình, giữ giá trị `@dragonoid`

Lệnh này chỉ dùng được khi có **cả** `#Beginning_Eden` **và** chế độ sovereign (`@star_king` hoặc `genesis;`). Khi chạy, nó in thông báo rồi dừng chương trình với mã 0:

```veldanava
@star_king
...
invoke main():
    revelation(1);
    Initialize_Heaven;          // in "[Initialize_Heaven] Runtime reset complete ..." rồi dừng
    revelation(2);              // dòng này không chạy
;
```

### `@dragonoid`: đánh dấu biến "bền"

Đặt trước khai báo biến để đánh dấu biến cần giữ giá trị khi `Initialize_Heaven` chạy. Cần `#Beginning_Eden`.

```veldanava
@dragonoid establish origin_integer32 persistent = 0;
```

Trên VM, thông báo của `Initialize_Heaven` ghi "dragonoid values preserved". Vì chương trình dừng ngay sau đó, ý nghĩa thực tế là giá trị được ghi nhận lúc dừng.

---

## 6. Kiểu dữ liệu

| Kiểu | Nghĩa | Ví dụ |
|---|---|---|
| `origin_integer32` | số nguyên 32 bit có dấu | `origin_integer32 n = 5;` |
| `origin_integer64` | số nguyên 64 bit có dấu | `origin_integer64 big = 5000000000;` |
| `origin_unsigned32` | số nguyên 32 bit không dấu | `origin_unsigned32 u = 7;` (VM; native báo lỗi với literal) |
| `origin_unsigned64` | số nguyên 64 bit không dấu | `origin_unsigned64 u = 7;` (VM) |
| `astral_float32` | số thực 32 bit | khai báo kiểu số thực |
| `astral_float64` | số thực 64 bit | khai báo kiểu số thực (FFI không hỗ trợ) |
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
  genus Box:
      establish origin_integer32 v;
      invoke get(self: Box) -> origin_integer32:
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
Sanction:
    revelation();
    Sanc_genus Point();
    Sanc_invoke double_x();
;

genesis genus Point:
    genesis establish origin_integer32 x;
    genesis establish origin_integer32 y;
    genesis invoke double_x(self: Point) -> origin_integer32:
        genesis deliverance self.x + self.x;
    ;
;

genesis invoke main():
    genesis establish Point p = Point(2, 3);
    genesis revelation(p.double_x());   // 4
;
```

- Trường của class khai báo bằng `establish`.
- Tạo đối tượng: `Point(2, 3)`, truyền giá trị các trường theo thứ tự.
- Gọi method: `p.double_x()`.

### `composaggregate`: struct

Viết giống class nhưng chỉ có trường, không có method:

```veldanava
genesis composaggregate Pair:
    genesis establish origin_integer32 left;
    genesis establish origin_integer32 right;
;
```

Cần `Sanc_composaggregate Pair();` trong `Sanction:`.

### `spatial_link_core_to`: con trỏ

```veldanava
genesis establish origin_integer32 x = 11;
genesis establish spatial_link_core_to origin_integer32 p = &x;   // p trỏ tới x
genesis revelation(*p);                                           // 11
genesis *p = 13;                                                  // ghi qua con trỏ
```

- `&x` lấy địa chỉ.
- `*p` đọc hoặc ghi giá trị mà con trỏ trỏ tới.

### `bond`: tham chiếu

`bond` là tham chiếu: tên khác của cùng một biến, dùng cú pháp không cần `*`.

```veldanava
genesis establish origin_integer32 x = 1;
genesis establish bond origin_integer32 r = &x;
genesis revelation(r);          // 1
```

Ghi chú: đọc qua `bond` được phép. Ghi qua `bond` bị trình kiểm tra sở hữu từ chối (`Cannot dereference immutable reference as mutable`). Nếu cần ghi qua địa chỉ, dùng `spatial_link_core_to` như ví dụ trên.

Các ví dụ trong mục này đã chạy đúng trên cả VM và native (xem mục 14).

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
genesis establish uncertainty<origin_integer32> n = void();
genesis revelation(fallback_extract(n, 99));     // 99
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
genesis establish causality<origin_integer32, origin_integer32> r = breached(3);
genesis recognition r:
    fulfilled(ok):
        genesis revelation(ok);
    ;
    breached(err):
        genesis revelation(err);      // in 3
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
| `chain` | `modules/chain.veldanava` | `rune_at`, `cardinality`, `concordance`, `fragment`, `rune_fusion`, `seek_rune` |
| `origin_integer` | `modules/origin_integer.veldanava` | `to_inscription` |
| `revelation` | `modules/revelation.veldanava` | `receive_line`, `read_archive`, `inscribe_archive`, `inscribe_bytes`, `inscribe_heap` |

Ví dụ:

```veldanava
Incorporate chain;
Incorporate origin_integer;

Sanction:
    revelation();
    chain<->cardinality();
    origin_integer<->to_inscription();
;

genesis invoke main():
    genesis establish inscription s = "abcd";
    genesis revelation(chain<->cardinality(s));               // 4
    genesis revelation(origin_integer<->to_inscription(42));  // 42
;
```

### `realm`: nhóm hàm trong module

Trong file module, `realm <tên>:` gom các hàm của một module. Hàm công khai khai báo bằng `proclaim`:

```veldanava
realm origin_integer:
    proclaim invoke to_inscription(x: origin_integer32) -> inscription:
        deliverance 0;
    ;
;
```

Ghi chú: thân hàm trong module thường là một khai báo "chữ ký" (ví dụ `deliverance 0;`). Phần thật được cài đặt trong trình biên dịch và VM.

### `foreign`: khai báo hàm bên ngoài

```veldanava
genesis foreign invoke bad(v: origin_integer32) -> origin_integer32;
```

FFI chỉ hỗ trợ các kiểu: `origin_integer32`, `origin_integer64`, `origin_unsigned32`, `origin_unsigned64`, `judgment`. Dùng kiểu khác sẽ báo lỗi `extern func ... FFI supports only ...`.

---

## 12. Hàm dựng sẵn (builtin)

Hàm dựng sẵn không cần `Incorporate`, nhưng vẫn phải cấp phép trong `Sanction:` nếu dùng (ví dụ `revelation();`).

| Hàm | Nghĩa |
|---|---|
| `revelation(a, b, ...)` | in các giá trị, mỗi giá trị một dòng |
| `domain_span(n)` | dãy `0 .. n-1`, dùng với `traverse` |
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
Sanction:
    revelation();
    invocation_count();
    invocation_arguments();
;

genesis invoke main():
    genesis revelation(invocation_count());          // 2 (khi chạy: ... -- alpha beta)
    genesis revelation(invocation_arguments(0));     // alpha
;
```

Chạy: `./build/veldanc program.veldanava -- alpha beta` (VM) hoặc `./program alpha beta` (native).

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

Native là trình biên dịch sinh file chạy trực tiếp (`--native`). Đã kiểm chứng: class (`genus`), struct, con trỏ, `bond`, Option/Result, `recognition`, `fate`, mảng, `invocation_count`/`invocation_arguments` và module `chain`/`origin_integer` đều chạy đúng trên native. Các chỗ chưa hỗ trợ:

- Kiểu `rune`. Thông báo: `kiểu 'rune' chưa được hỗ trợ khi biên dịch native`.
- Literal cho kiểu không dấu (`origin_unsigned32 u = 7;`). Thông báo: `không gán được kiểu 'origin_integer32' cho 'u' kiểu 'origin_unsigned32'`.
- Một số hàm module, ví dụ `math<->tan`. Thông báo: `hàm 'math<->tan' chưa được hỗ trợ khi biên dịch native`.

Native sẽ báo lỗi rõ ràng thay vì sinh mã sai. Khi không chắc, chạy trên VM trước.

## 15. Lỗi thường gặp

| Thông báo | Nguyên nhân | Cách sửa |
|---|---|---|
| `genesis prefix required for 'invoke'` | Thiếu `genesis` trước từ khóa trong thân hàm | Thêm `genesis`, hoặc khai báo trong `Genesis:`, hoặc dùng `@star_king` |
| `SANCTION ERROR ... add 'Sanc_invoke f();'` | Hàm do bạn viết chưa được cấp phép | Thêm `Sanc_invoke f();` vào `Sanction:` |
| `missing ';' to close this verdict branch` | Nhánh `verdict`, `nextlaw` hoặc `otherwise` thiếu `;` | Thêm `;` đúng thụt lề với dòng tiêu đề |
| `Method call on non-class type module<chain>` | Chưa `Incorporate chain;`, hoặc chạy trình biên dịch từ thư mục khác gốc repo | Thêm `Incorporate`, chạy từ gốc repo |
| `Cannot assign to const variable 'k'` | Gán lại biến `immutable` | Dùng `establish` nếu cần gán lại |
| `'x()' is a builtin operator, not a language keyword` | Liệt kê hàm dựng sẵn trong `Genesis:` | Chỉ liệt kê từ khóa, hàm dựng sẵn cấp phép trong `Sanction:` |
| `[NATIVE ERROR] kiểu 'rune' chưa được hỗ trợ` | Native chưa có kiểu này | Chạy trên VM hoặc bỏ kiểu đó |
| `Unknown identifier 'x'` | Dùng tên không khai báo, hoặc tên cũ đã đổi | Kiểm tra mục 13 |
| `PARSE ERROR ... unexpected ':'` khi viết `foo::bar()` | Dùng `::` đã bỏ | Viết `foo<->bar()` |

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
| `genesis` | tiền tố bắt buộc (tầng 1) |
