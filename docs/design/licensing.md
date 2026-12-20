# Cấp phép và từ khóa: thiết kế đã chốt

Trạng thái: **đã cài đặt** (C++ và bộ tự biên dịch, `bootstrap.sh` OK, errcmp 199 ok 0 bad). Tính đến `cc79646` và các commit sau đó:
- Loại biến trong `Sanction:` (`establish`, `immutable`, `vessel_of_creation`), phạm vi `Genesis_Imperium` / `Celestial_Innheritance` / `Omniversal_Providence` (mặc định cấm), cầu nối `->+<-` (kể cả chuỗi từ khóa cùng dòng), `[POWER CONFLICT]`, `Sanc_invoke` / `Sanc_genus` / `Sanc_composaggregate`.
- Migrate: 109 tệp ngoài selfhost và 31 tệp NOLIC (mỗi tệp thêm một dòng `establish;`, đã duyệt); 53 tệp selfhost đã dry-run, không cần thêm cấp phép; 5 tệp NOLIC không đổi.

## 1. Hai bảng## 1. Hai bảng: Genesis và Sanction

**`Genesis:` chỉ liệt kê tên từ khóa.** Không có loại, không có tham số.

```
Genesis:
    verdict;
    establish;
    immutable;
    vessel_of_creation;
    invoke;
    genus;
;
```

**`Sanction:` liệt kê quyền.** Mỗi mục thuộc một trong các nhóm:

| Nhóm | Dạng khai báo | Ghi chú |
|---|---|---|
| Toán tử | `unification;` `separation;` ... hoặc `Primordial_Actuation;` | `+ - * /` mặc định; `Primordial_Actuation` cấp mọi toán tử |
| Kiểu | `origin_integer32;` ... hoặc `Existential_Archetype;` | Kiểu của biến, tham số, giá trị trả về |
| Loại biến | `establish;` `immutable;` `vessel_of_creation;` | **Cấp theo loại**, không theo tên biến |
| Phạm vi | `Genesis_Imperium;` `Celestial_Innheritance;` `Omniversal_Providence;` | Hoặc `Ontological_Dominion;` cho cả ba |
| Hàm | `Sanc_invoke f;` | **Cả loại lẫn tên** |
| Class | `Sanc_genus Foo;` | **Cả loại lẫn tên** |
| Struct | `Sanc_composaggregate Bar;` | **Cả loại lẫn tên** |
| Hàm dựng sẵn | `revelation();` | Tên hàm builtin hoặc hàm module |

**Tiền tố `genesis` là dự phòng.** `genesis verdict ...` vẫn dùng được, nhưng chỉ khi khai báo bị quên trong `Genesis:`. Dạng chuẩn là khối `Genesis:`.

## 2. Khai báo cần đủ cả hai bên

Một khai báo chỉ dùng được khi:
- từ khóa của nó có trong `Genesis:` (hoặc được cấp qua cầu nối, xem mục 4), và
- quyền của nó có trong `Sanction:`: loại biến cho biến; `Sanc_*` theo tên cho hàm, class, struct; phạm vi nếu có.

Thiếu bên nào thì báo lỗi tương ứng: `PARSE ERROR` cho thiếu từ khóa, `SANCTION ERROR` cho thiếu quyền.

## 3. Phân bên trên một dòng

Trong một câu lệnh, mỗi thành phần thuộc một bên:

- **Genesis:** từ khóa và tên. Ví dụ `verdict`, `i`.
- **Sanction:** toán tử, kiểu, loại biến, phạm vi. Ví dụ `+`, `var`, `i32`.

Ví dụ: `verdict i + 1 == 2:` có `verdict` và `i` thuộc Genesis, `+` thuộc Sanction.
`verdict var i32 i + 1` có thêm `var` và `i32` thuộc Sanction.

**Kiểu tiền tố và loại biến.** Con trỏ (`spatial_link_core_to`) và tham chiếu (`bond`) là tiền tố kiểu, không phải từ khóa khai báo. Khai báo chúng vẫn là khai báo biến nên phải có loại biến tương ứng trong `Sanction:` (`establish`, `immutable` hoặc `vessel_of_creation`). Đã kiểm: thiếu `establish;` báo lỗi với `establish bond ...`; thiếu `immutable;` báo lỗi với `immutable bond ...`. Không thêm loại biến riêng cho `bond`.

## 4. Cầu nối `->+<-`

`sanction ->+<- genesis` nối hai bên trên **đúng dòng đó**:
- Bên nào trên dòng còn thiếu thì cầu nối khai báo ngầm bên đó, chỉ cho dòng này.
- Không lan sang các dòng thân khối bên dưới. Dòng thân phải khai báo đầy đủ.
- Dòng không có cầu nối: không có khai báo ngầm.

Ví dụ:

```
sanction ->+<- genesis verdict i + 1 == 2:   // verdict, i, + đều được cấp trên dòng này
    revelation(i);                            // dòng thân: phải khai báo đủ
;
```

## 5. Lỗi "xung đột quyền năng"

`sanction` và `genesis` đứng liền nhau mà không có `->+<-` thì báo:

```
[POWER CONFLICT] xung đột quyền năng tại dòng N: 'sanction' và 'genesis' không được đứng liền nhau. Nối bằng '->+<-': sanction ->+<- genesis <từ khóa> ...
```

## 6. Module và test

- **Module có sẵn được miễn** kiểm cấp phép cho khai báo bên trong (`modules/*.veldanava`). `module_loader` đánh dấu AST của module là tin cậy, và bỏ qua kiểm `Genesis:`/`Sanction:` cho các khai báo của module. Người dùng vẫn gọi hàm module qua `name();` trong `Sanction:` của mình.
- **Tệp `tests/negative/`** không áp tự động; mỗi tệp được duyệt riêng, vì nhiều tệp cố ý thiếu cấp phép.

## 7. Ngoài phạm vi, chưa quyết

- Kế hoạch migrate: khoảng 197 tệp `.veldanava` và 44 tệp selfhost dùng biến, cần thêm `Genesis:` và `Sanction:`; test dùng `sanction ->+<- genesis invoke/genus` cần viết lại. Chưa quyết: làm ngay bằng script dry-run, chỉ dry-run trước, hay hoãn.
- Lộ trình sau khi có kế hoạch: cài C++, port selfhost, bootstrap, chạy test.
