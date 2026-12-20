# Cấp phép và từ khóa: thiết kế đã chốt

Trạng thái: **đã cài đặt** (C++ và bộ tự biên dịch, `bootstrap.sh` OK, errcmp 199 ok 0 bad). Tính đến `cc79646` và các commit sau đó:
- Loại biến trong `Sanction:` (`establish`, `immutable`, `vessel_of_creation`), phạm vi `Genesis_Imperium` / `Celestial_Innheritance` / `Omniversal_Providence` (mặc định cấm), `Sanc_invoke` / `Sanc_genus` / `Sanc_composaggregate`.
- Migrate: 109 tệp ngoài selfhost và 31 tệp NOLIC (mỗi tệp thêm một dòng `establish;`, đã duyệt); 53 tệp selfhost đã dry-run, không cần thêm cấp phép; 5 tệp NOLIC không đổi.

## 1. Hai bảng: Genesis và Sanction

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
| Hàm | `Sanc_invoke f();` | **Cả loại lẫn tên** |
| Class | `Sanc_genus Foo();` | **Cả loại lẫn tên** |
| Struct | `Sanc_composaggregate Bar();` | **Cả loại lẫn tên** |
| Hàm dựng sẵn | `revelation();` | Tên hàm builtin hoặc hàm module |

**Tiền tố `genesis` đã bỏ.** `genesis verdict ...` bị từ chối: `[PARSE ERROR] tiền tố 'genesis' đã bỏ tại dòng N: viết trần 'verdict' và khai báo nó trong khối Genesis:`. Từ khóa viết trần, khai báo trong khối `Genesis:`.

## 2. Khai báo cần đủ cả hai bên

Một khai báo chỉ dùng được khi:
- từ khóa của nó có trong `Genesis:` (không còn cầu nối, xem mục 4), và
- quyền của nó có trong `Sanction:`: loại biến cho biến; `Sanc_*` theo tên cho hàm, class, struct; phạm vi nếu có.

Thiếu bên nào thì báo lỗi tương ứng: `PARSE ERROR` cho thiếu từ khóa, `SANCTION ERROR` cho thiếu quyền.

## 3. Phân bên trên một dòng

Trong một câu lệnh, mỗi thành phần thuộc một bên:

- **Genesis:** từ khóa và tên. Ví dụ `verdict`, `i`.
- **Sanction:** toán tử, kiểu, loại biến, phạm vi. Ví dụ `+`, `var`, `i32`.

Ví dụ: `verdict i + 1 == 2:` có `verdict` và `i` thuộc Genesis, `+` thuộc Sanction.
`verdict var i32 i + 1` có thêm `var` và `i32` thuộc Sanction.

**Kiểu tiền tố và loại biến.** Con trỏ (`spatial_link_core_to`) và tham chiếu (`bond`) là tiền tố kiểu, không phải từ khóa khai báo. Khai báo chúng vẫn là khai báo biến nên phải có loại biến tương ứng trong `Sanction:` (`establish`, `immutable` hoặc `vessel_of_creation`). Đã kiểm: thiếu `establish;` báo lỗi với `establish bond ...`; thiếu `immutable;` báo lỗi với `immutable bond ...`. Không thêm loại biến riêng cho `bond`.

## 4. Đã bỏ cầu nối `->+<-` và tiền tố `genesis`

Không còn khai báo ngầm. Mọi hàm, class, struct, toán tử, loại biến, phạm vi và từ khóa phải được khai báo tường minh trong `Genesis:` hoặc `Sanction:`. `sanction ->+<- genesis ...` là lỗi cú pháp. Từ `sanction` viết thường không còn là từ khóa.

Từ khóa không còn tiền tố `genesis`: viết trần, nhưng phải có trong khối `Genesis:` (thiếu thì báo `keyword '…' chưa được khai báo`). Cú pháp cấp phép:

- `Sanc_invoke <tên>();`, `Sanc_genus <tên>();`, `Sanc_composaggregate <tên>();`: bắt buộc có `()`, tên và ngoặc viết liền nhau. Không có dạng không ngoặc.
- Hàm của module viết `module<->hàm();` trần trong `Sanction:` (ví dụ `chain<->cardinality();`). Tên đủ điều kiện trong `Sanc_invoke` cũng được chấp nhận: `Sanc_invoke chain<->cardinality();`.

Ngoại lệ duy nhất cho khai báo: **`@star_king`** (chế độ tối cao) miễn khai báo.

## 5. Đã bỏ lỗi "xung đột quyền năng"

Lỗi `[POWER CONFLICT]` không còn vì không còn cầu nối để nối `sanction` với `genesis`.

## 6. Module và test

- **Module** (`modules/*.veldanava`) nay có khối `Genesis:` và `Sanction:` tường minh, gồm cả khai báo hàm của chính module (ví dụ `Sanc_invoke chain<->cardinality();`). Khi biên dịch trực tiếp, module phải tự khai báo đủ (đã kiểm: các module compile được).
- **Tệp `tests/negative/`** không được migrate tự động; cần duyệt riêng từng tệp, vì nhiều tệp cố ý thiếu khai báo hoặc cố ý sai. Ca `sanction_bridge_removed.veldanava` kiểm rằng `sanction ->+<- genesis` bị từ chối.

## 7. Trạng thái migrate

Đã làm trên nhánh:

- Bỏ tiền tố `genesis` ở đầu dòng trong 168 tệp `.veldanava` (1294 chỗ). Khối `genesis:` viết thường đổi thành `Genesis:` (8 tệp).
- Thêm khai báo tường minh (`Genesis:`/`Sanction:`) do trình biên dịch yêu cầu, lặp theo thông báo lỗi. Gồm cả module và các tệp `tests/positive`, `tests/native`, `showcase`.
- Đổi dạng `Sanc_* tên;` sang `Sanc_* tên();`.
- Selfhost parser nhận `Sanc_*` với tên đủ điều kiện (`module<->hàm()`), khớp C++.

Kết quả kiểm tra (trên đĩa, chưa commit):

- `tests/test_runner.py`: 138/138.
- `selfhost/parser/check.py`: 138/138 khớp.
- `selfhost/ownership/check.py`: 177/177 khớp.
- `selfhost/native/bootstrap.sh`: BOOTSTRAP OK, errcmp 195 ok, 0 bad.
- `ctest`: 7/8. `selfhost_lexer_suite` đỏ từ trước, không liên quan.

Còn mở:

- Tệp selfhost lexer `selfhost/lexer/lexer.veldanava` chưa migrate: lỗi runtime cũ `thiếu phạm vi truy cập cho invoke 'peek'`.
- 25 tệp mảnh ghép selfhost (`header is required`) và các ca `ownership/cases` cố ý lỗi không được migrate tự động.
- Tài liệu ví dụ trong `README.md`, `docs/QUICKSTART.md`, `docs/LANGUAGE_RULES.md` vẫn còn tiền tố `genesis`, chưa được kiểm bằng trình biên dịch.
- Lộ trình sau: C++, selfhost, bootstrap, test (đã xong ở trên).
