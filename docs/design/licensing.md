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
| Hàm dựng sẵn | `revelation();` | Tên hàm builtin: bắt buộc, không vào Genesis. Hàm module đủ tên (ví dụ `chain<->rune_fusion();`) cũng bắt buộc |
| Lệnh runtime có cấp phép | `Initialize_Heaven;` | Không vào Genesis. Cần thêm `@star_king`, `#Beginning_Eden` và một biến `@dragonoid` khai báo trước |

**Tiền tố `genesis` đã bỏ.** `genesis verdict ...` bị từ chối: `[PARSE ERROR] tiền tố 'genesis' đã bỏ tại dòng N: viết trần 'verdict' và khai báo nó trong khối Genesis:`. Từ khóa viết trần, khai báo trong khối `Genesis:`.

## 2. Khai báo cần đủ cả hai bên

Một khai báo chỉ dùng được khi:
- từ khóa của nó có trong `Genesis:` (không còn cầu nối, xem mục 4), và
- quyền của nó có trong `Sanction:`: loại biến cho biến; `Sanc_*` theo tên cho hàm, class, struct; phạm vi nếu có.

Thiếu bên nào thì báo lỗi tương ứng: `PARSE ERROR` cho thiếu từ khóa, `SANCTION ERROR` cho thiếu quyền.

## 3. Phân bên trên một dòng

Trong một câu lệnh, mỗi thành phần thuộc một bên:

- **Genesis:** từ khóa. Ví dụ `verdict`, `establish`. Tên biến (như `i`) không thuộc Genesis.
- **Sanction:** toán tử, kiểu, loại biến, phạm vi. Ví dụ `unification` (cho `+`), `origin_integer32` (kiểu), `establish` (loại biến).

Ví dụ: `verdict i + 1 == 2:` cần `verdict` trong `Genesis:` và `unification;` trong `Sanction:` (cho `+`). Biến `i` được khai báo bằng `establish`: cần `establish;` trong `Genesis:` (từ khóa) và `establish;` trong `Sanction:` (loại biến).

Chương trình đầy đủ (biên dịch và chạy được, in `1`):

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
    unification;
    establish;
    origin_integer32;
    Omniversal_Providence;
;

Omniversal_Providence invoke main():
    establish origin_integer32 i = 1;
    verdict i + 1 == 2:
        revelation(i);
    ;
;
```

**Kiểu tiền tố và loại biến.** Con trỏ (`spatial_link_core_to`) và tham chiếu (`bond`) là tiền tố kiểu, không phải từ khóa khai báo. Khai báo chúng vẫn là khai báo biến nên phải có loại biến tương ứng trong `Sanction:` (`establish`, `immutable` hoặc `vessel_of_creation`). Đã kiểm: thiếu `establish;` báo lỗi với `establish bond ...`; thiếu `immutable;` báo lỗi với `immutable bond ...`. Không thêm loại biến riêng cho `bond`.

## 4. Đã bỏ cầu nối `->+<-` và tiền tố `genesis`

Không còn khai báo ngầm. Mọi hàm, class, struct, toán tử, loại biến, phạm vi và từ khóa phải được khai báo tường minh trong `Genesis:` hoặc `Sanction:`. `sanction ->+<- genesis ...` là lỗi cú pháp. Từ `sanction` viết thường không còn là từ khóa.

Từ khóa không còn tiền tố `genesis`: viết trần, nhưng phải có trong khối `Genesis:` (thiếu thì báo `keyword '…' chưa được khai báo`). Cú pháp cấp phép:

- `Sanc_invoke <tên>();`, `Sanc_genus <tên>();`, `Sanc_composaggregate <tên>();`: bắt buộc có `()`, tên và ngoặc viết liền nhau. Không có dạng không ngoặc.
- Hàm của module viết `module<->hàm();` trần trong `Sanction:` (ví dụ `chain<->cardinality();`). Tên đủ điều kiện trong `Sanc_invoke` cũng được chấp nhận: `Sanc_invoke chain<->cardinality();`.

Ngoại lệ duy nhất cho khai báo: **`@star_king`** (chế độ tối cao) miễn khai báo.

Đã kiểm (`math<->tan`, không trùng builtin): `Sanction:` có `math<->tan();` trần hoặc `Sanc_invoke math<->tan();` đều được chấp nhận; thiếu cả hai thì báo `function 'math<->tan' is not sanctioned`. C++ và bộ tự biên dịch khớp.

**Đã sửa:** kiểm Sanction không còn bỏ qua lời gọi có tên trùng hàm dựng sẵn. Mọi lời gọi, kể cả `chain<->cardinality`, phải có `tên();` (hàm dựng sẵn) hoặc `Sanc_invoke tên();` (hàm người dùng) trong `Sanction:`. Có test `tests/negative/builtin_qualified_no_sanction`.

## 5. Đã bỏ lỗi "xung đột quyền năng"

Lỗi `[POWER CONFLICT]` không còn vì không còn cầu nối để nối `sanction` với `genesis`.

## 6. Module và test

- **Module** (`modules/*.veldanava`) có khối `Genesis:` và `Sanction:` tường minh, gồm cả khai báo hàm của chính module (ví dụ `Sanc_invoke chain<->cardinality();`). Biên dịch trực tiếp thì module phải tự khai báo đủ.
- **Tệp `tests/negative/`**: mỗi ca có `.errmsg` (60/60) để kiểm đúng lý do lỗi, không chỉ mã thoát. Ca `sanction_bridge_removed.veldanava` (cố ý dùng `->+<-`) kiểm rằng cầu nối bị từ chối bằng `unexpected '->'`. Ca `genesis_prefix_in_block`, `genesis_prefix_toplevel`, `sanction_keyword_bare` kiểm lỗi tiền tố `genesis` và từ khóa trần trong `Sanction:`.
- **Bộ ca ownership** (`selfhost/ownership/cases/`): kiểm bằng `selfhost/ownership/check.py` (so thông báo với C++), không dùng `.errmsg`.

## 7. Trạng thái migrate

Đã làm trên nhánh:

- Bỏ tiền tố `genesis` ở đầu dòng trong các tệp `.veldanava` (khối `genesis:` đổi thành `Genesis:`).
- Thêm khai báo tường minh (`Genesis:`/`Sanction:`) do trình biên dịch yêu cầu. Gồm module, `tests/positive`, `tests/native`, `showcase`.
- Đổi dạng `Sanc_* tên;` sang `Sanc_* tên();`. Dạng không ngoặc không còn hợp lệ.
- Selfhost parser nhận `Sanc_*` với tên đủ điều kiện (`module<->hàm()`), khớp C++.
- Selfhost parser: `module<->từ_khóa` không bị coi là từ khóa; `genesis` ở thân khối và top-level báo perr 36 (tiền tố đã bỏ), khớp C++.
- Migrate cấp phép: 109 tệp giữ nguyên; 31 tệp NOLIC đã khôi phục `establish;`. Nhóm 5 tệp NOLIC (không dùng `establish`): người dùng chọn thêm `establish;` vào `Sanction:`. Thực tế grep ra 6 tệp ứng viên (`tests/native_errors/compile_break_outside_loop`, `compile_no_main`, `runtime_tan90`, `tests/ownership/discard_temp`, `free_param`, `tests/positive/test_main_exit_code`); cả 6 đã thêm dòng này, kết quả biên dịch và chạy trước/sau giống hệt.

Còn mở:

- Tái cấu trúc selfhost từ `perr_set` sang `throw` (không đổi hành vi): người dùng chọn không làm.
- Lỗi kiểu (`[TYPE ERROR]`) chỉ C++ kiểm; bộ tự biên dịch không kiểm kiểu nên các ca fuzz chỉ bị C++ từ chối là ngoài phạm vi parser.
- Selfhost lexer có mã thoát 2 khi thụt lề sai (xem `selfhost/README.md`), khác `veldanc` (1); chỉ đối chiếu lỗi, không đối chiếu mã.
- Tài liệu ví dụ trong `README.md`, `docs/QUICKSTART.md`, `docs/LANGUAGE_RULES.md`: xem mục tương ứng bên dưới.

