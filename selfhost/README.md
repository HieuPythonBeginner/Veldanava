# Tự biên dịch (self-host)

Mục tiêu: trình biên dịch Veldanava viết bằng Veldanava, biên dịch native ra ELF x86-64,
và cuối cùng tự dịch chính nó.

Trình biên dịch hiện tại là C++ (`Veldanava/compiler/`). Việc port theo từng giai đoạn,
mỗi giai đoạn có bộ đối chiếu với bản C++.

## Trạng thái

| Giai đoạn | Nội dung | Trạng thái |
|---|---|---|
| 1 | Bộ phân tích từ vựng (`lexer.cpp`) | Xong: `selfhost/lexer/lexer.veldanava`. `lexer/check.py` khớp 265/265 |
| 2 | Bộ phân tích cú pháp và AST (`parser.cpp`, `ast.h`) | Xong: `selfhost/parser/parser.veldanava` (kèm kiểm tra Sanction). `parser/check.py` khớp 146/146 (mã thoát và cây AST); `parser/check_msgs.py` khớp 34/34 thông báo lỗi |
| 3 | Kiểm tra kiểu và quyền sở hữu (`typechecker`, `ownership`) | Xong: typechecker `selfhost/typechecker/` (`tc_infer.veldanava`, `tc_check.veldanava`) chưa có bộ đối chiếu riêng, được kiểm gián tiếp qua `errcmp` 203/203. Ownership thường `normal_ownership.veldanava` và heap `heap_ownership.veldanava`: `ownership/check.py` khớp 185/185. Ca `test_ref_mutation` nay khớp: cả hai báo `[OWNERSHIP ERROR] Cannot dereference immutable reference as mutable` |
| 4 | Sinh mã native (`native_codegen.cpp`) và ghi ELF | Xong theo bộ đối chiếu: `check_gen` 44/44 (gồm `tests/native_ffi`); `errcmp.py` 236/236 khớp (mã thoát và, khi thành công, ELF từng byte). Driver `cg_main` đủ chuỗi: lex → parse → sanction → ownership thường → heap → typecheck → sinh mã → ELF |
| 5 | Biên dịch chính trình biên dịch Veldanava bằng bản native Veldanava | Xong: `selfhost/native/bootstrap.sh` (G1 == G2, G2 == G3 từng byte; G2 đạt 44/44 `check_gen` và 236/236 `errcmp`). Xem mục giai đoạn 5 |

## Giai đoạn 2: bộ phân tích cú pháp và AST

- `parser/parser.veldanava`: port của `parser.cpp` (cùng ngữ pháp, cùng cây AST của `ast.h`),
  gồm cả `validate_sanctions` và `parse_source`. Biên dịch native bằng `veldanc`. Chạy
  `./ast <tệp>` để in cây theo định dạng số nguyên.
- `parser/dump_ast.cpp`: trình in cây chuẩn, dựng từ `parser.cpp` và `lexer.cpp` của C++.
  Gọi `validate_sanctions` sau khi phân tích, như `main.cpp`.
- `parser/check.py`: biên dịch cả hai, so đầu ra trên mọi tệp trong `tests/positive`,
  `tests/negative`, `tests/native`, `tests/native_errors`, `tests/ownership`, `tests/demo`.
  Đã nối vào ctest (`selfhost_parser_suite`).

Bố cục bộ nhớ (parser Veldanava): mỗi nút 12 slot (trường 10 = vị trí văn bản kiểu trong
arena, trường 11 = độ dài). Văn bản kiểu canonical nằm trong arena từ `TA`, mỗi byte một slot.
Chạy bằng `bare_genesis(POOL * 5)`: nhỏ hơn có thể báo lỗi truy cập ngoài vùng.

Mã thoát: 2 = lỗi cú pháp, 1 = lỗi Sanction (khớp `main.cpp`). Khi cả hai bên cùng
lỗi thì mã phải trùng nhau.

Khác biệt đã biết:
- Tên được băm (`h = (h*31 + byte) mod 1000003`), nên hai tên khác nhau có thể trùng băm.
  Đối chiếu hiện tại không gặp trường hợp này.
- Parser C++ không đánh số dòng/cột cho nút AST, nên bản Veldanava cũng không.
- Kiểm tra Sanction duyệt cả thân hàm (`invoke`), phép toán và lời gọi trong
  điều kiện `verdict`, `endure`, `recognition`. Đã đối chiếu với C++ trên các tệp probe.
- `invoke` lồng trong `verdict`, `endure`, `fate` cũng phải có `Sanc_invoke`
  (đã sửa ở cả C++ và Veldanava, có test `tests/negative/nested_fn_no_sanction`).
- Từ khóa `Sanc_invoke`, `Sanc_genus`, `Sanc_composaggregate` được bộ tách chữ và
  parser Veldanava nhận diện (token 95, 96, 97), giống `token.h` của C++.

Chạy đối chiếu thủ công (từ gốc repo):

    VELDANC=/đường/veldanc python3 selfhost/parser/check.py

## Giai đoạn 1: bộ phân tích từ vựng

- `lexer/lexer.veldanava`: port của `lexer.cpp`. Biên dịch native bằng `veldanc`,
  chạy `./lex <tệp>` để in token. Mỗi token in 3 dòng: mã loại (giá trị enum
  `TokenType` trong `token.h`), dòng, cột.
- `lexer/dump_tokens.cpp`: trình in token chuẩn, dựng từ `lexer.cpp` của C++.
- `lexer/check.py`: biên dịch cả hai, so đầu ra trên mọi tệp `.veldanava` trong repo
  và trong `lexer/cases/` (ca khó: f-string, escape, số có dấu chấm, toán tử ghép,
  chỉ thị lỗi, UTF-8, thụt lề sai). Đã nối vào ctest (`selfhost_lexer_suite`).

Khác biệt đã biết: khi thụt lề không nhất quán, C++ không in token nào (ngoại lệ),
lexer Veldanava in các token trước đó rồi thoát mã 2. Chỉ mã thoát được đối chiếu.

Giới hạn: ngăn xếp thụt lề tối đa 512 mức.

Chạy đối chiếu thủ công (từ gốc repo):

    VELDANC=/đường/veldanc python3 selfhost/lexer/check.py

## Giai đoạn 5: tự biên dịch (bootstrap)

Chạy (từ bất kỳ thư mục nào, cần `VELDANC`):

    VELDANC=/đường/veldanc selfhost/native/bootstrap.sh [thư mục làm việc]

Các bước:

1. `build_gen.py` ghép toàn bộ bộ biên dịch (lexer/parser, ownership, typechecker, cg_*, driver) thành `cg.veldanava`, rồi C++ `veldanc` biên dịch ra G1.
2. G1 biên dịch `cg.veldanava` ra G2. G2 biên dịch `cg.veldanava` ra G3.
3. Kiểm điểm cố định: G1 == G2 và G2 == G3 từng byte.
4. `check_gen.py` và `errcmp.py` chạy với G2 thay cho bản C++.

Kết quả đo: G1 == G2, G2 == G3 (từng byte). G2 khớp 44/44 `check_gen` (gồm 3 ca FFI, không còn ca bỏ qua) và 236/236 `errcmp` (bad 0).

Ghi chú:
- `veldanc` (C++) vẫn cần để dựng G1 từ đầu. Sau đó, việc biên dịch trình biên dịch không còn cần C++.
- Phải chạy từ gốc repo (hoặc qua script): `Incorporate` nạp `modules/<tên>.veldanava` theo đường dẫn tương đối cwd. Chạy từ thư mục khác cho lỗi `Method call on non-class type module<chain>` không liên quan đến mã.
- Artifact nằm ngoài repo (mặc định `/tmp/veldanava-bootstrap`).

## Giai đoạn 4: trạng thái và khoảng cách đã biết

Kiểm chứng (từ gốc repo, cần `VELDANC`):

- `build_gen.py /tmp/gen/cg.veldanava` rồi `check_gen.py /tmp/gen/cg.veldanava.bin`: 25/25 ca
  `tests/native` khớp ELF C++ từng byte và đầu ra với `.expected`.
- `make_elf_case.py`, `check_blocks.py`: khối `Asm`, runtime và bộ ghi ELF khớp từng byte.
- `errcmp.py` (`VELDANC=… GEN=cg.veldanava.bin`): 236/236 ca khớp mã thoát và, khi cả hai thành công,
  khớp ELF từng byte (trên `tests/negative`, `tests/ownership`, `tests/native_errors`, `tests/positive`,
  `tests/native`).

Phần đã port trong `cg_core.veldanava`: số học 32/64 bit, so sánh, logic, hàm người dùng, biến cục bộ
và toàn cục (vô hướng, con trỏ, mảng literal), mảng cục bộ tĩnh `array[origin_integer32]` và
`array[origin_integer64]` (chỉ đọc/ghi đơn giản `a[i]`), mảng động (tham số, lời gọi trả mảng), `len`,
con trỏ `ptr` (`&`, `*`, số học, kiểm tra truy cập, kiểm tra phạm vi), `bond` cục bộ, heap
(`bare_genesis`, `primordial_release`, `genesis_memory`, `spatial_measure`, `manifest`, `akashic_read/write`),
`revelation` (in, `receive_line`, `read_archive`, `inscribe_archive`, `inscribe_bytes`, `inscribe_heap`),
chuỗi (`chain<->*`, `origin_integer<->to_inscription`, nối `+`, f-string), in con trỏ, `invocation_count`,
`invocation_arguments`, `labs`, `recognition`, Option/Result (`uncertainty`, `causality`),
`initialize_heaven`, khai báo Sanction trong thân, `Incorporate math` (module `math` nạp từ
`math_prefix.txt` cộng thân hàm từ `modules/math.veldanava`; kiểm module không nạp được là lỗi), và
lớp `genus`/`composaggregate`: trường `origin_integer32`, method có `self`, khởi tạo `Lớp(...)` trên khung,
đọc/ghi trường, truyền lớp làm tham số, gọi method (self là ô đầu tiên, như C++ `method_call`).

Các dạng C++ từ chối mà bản tự host cũng từ chối (khớp mã thoát, đã kiểm trên probe):

- Mảng `array[origin_integer64]` toàn cục (`emit_global_init`), `&a[i]` và `a[i] op= v` trên mảng i64.
- `deliverance` bên trong nhánh `fatebound`/`baseline` (C++ báo PARSE ERROR).

Mảng `array[origin_integer64]` làm tham số đã được port (ca `tests/native/i64_array_param`).

Đã port thêm: hàm trong `realm` cùng file (`ns<->f`, gọi qua Sanc_invoke `ns<->f();`); parser kiểm Sanction của hàm realm như C++.

Khoảng trống còn lại của bản tự host (đã biết, chưa làm):
- FFI (`foreign`/`extern`) đã có trong tự host: ELF động libc/libm (`elf_dyn_build`, GOT, DT_NEEDED), gọi SysV, `fflush(NULL)` trước mọi điểm thoát (`cg_exit_flush`). Khớp từng byte với C++ trên `tests/native_ffi`. Extern cùng tên với intrinsic io (`labs`, `invocation_*`) thì extern thắng, như C++.
- `cataclysm_of_fatality` (panic) chưa có trong tự host; C++ có (in `panic: <msg>`, thoát 1).
- File ELF do G2 ghi không có quyền thực thi (C++ đặt 0755). `bootstrap.sh` tự chmod; người dùng chạy G2 cần `chmod +x`.
- Module người dùng (`modules/<tên>.veldanava` với thân realm thật) chưa được nạp trong G2; chỉ `math` được nạp. C++ thì đã nạp mọi hàm `proclaim` của module không đi kèm repo (khớp VM cũ), nên G2 và C++ khác nhau ở ca này.

Thông điệp: parser tự host (`parser/parser.veldanava`) in đúng thông báo của C++ (`check_msgs.py` 34/34). Driver native `cg_main` (G2) thì không in thông báo lỗi, chỉ trả mã thoát; `errcmp` chỉ đối chiếu mã thoát cho các ca này.

Số liệu trên đo lại khi cập nhật tài liệu (2026-12-21) với `build/veldanc` của repo và G2 từ `bootstrap.sh`.

Trạng thái: giai đoạn 4 hoàn thành theo bộ đối chiếu trên (`check_gen` 44/44, `errcmp` 236/236).
Phạm vi chưa được đối chiếu là các đường C++ không có trong `tests/` và không nằm trong các probe đã kiểm.

Ghi chú:
- `cg_fail` ghi đè thông báo lỗi trước đó, nên thông báo cuối có thể không phải lỗi gốc.
- Typechecker (`tc_infer.veldanava`) có bộ đếm `tc_nerr` để driver thoát mã 1 khi có lỗi kiểu.
- Ownership và typechecker dùng chung vùng bộ nhớ (`NO_*`, `HO_*` và `TXA` gối nhau). Thứ tự chạy phải
  là ownership trước, rồi mới `tc_text_init`; `cg_main` đã làm đúng thứ tự này.
- `cg_main` và `build_gen.py` nằm trong `native/`; tệp ghép ra ngoài repo (`/tmp/gen`).

## Giai đoạn phát triển Selfhost: việc còn lại

Bootstrap đã đạt (G1 == G2 == G3, `check_gen` 44/44, `errcmp` bad 0). Các việc tiếp theo, theo thứ tự ưu tiên:

1. Nạp module người dùng (`Incorporate <tên>` với `modules/<tên>.veldanava` không đi kèm repo) trong G2, khớp C++.
2. Đưa `cataclysm_of_fatality` (panic) vào tự host, khớp C++ (`native_codegen.cpp`, nhánh `cataclysm_of_fatality`).
3. Đối chiếu typechecker và ownership bằng bộ riêng, hiện chỉ kiểm gián tiếp qua `errcmp`.
4. Driver `cg_main` in thông báo lỗi như C++ (hiện chỉ trả mã thoát).
5. Đặt quyền 0755 cho ELF do G2 ghi, thay vì nhờ `bootstrap.sh` chmod.
