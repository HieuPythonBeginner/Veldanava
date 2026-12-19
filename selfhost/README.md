# Tự biên dịch (self-host)

Mục tiêu: trình biên dịch Veldanava viết bằng Veldanava, biên dịch native ra ELF x86-64,
và cuối cùng tự dịch chính nó.

Trình biên dịch hiện tại là C++ (`Veldanava/compiler/`). Việc port theo từng giai đoạn,
mỗi giai đoạn có bộ đối chiếu với bản C++.

## Trạng thái

| Giai đoạn | Nội dung | Trạng thái |
|---|---|---|
| 1 | Bộ phân tích từ vựng (`lexer.cpp`) | Xong: `selfhost/lexer/lexer.veldanava` |
| 2 | Bộ phân tích cú pháp và AST (`parser.cpp`, `ast.h`) | Xong: `selfhost/parser/parser.veldanava` (kèm kiểm tra Sanction) |
| 3 | Kiểm tra kiểu và quyền sở hữu (`typechecker`, `ownership`) | Xong: typechecker `selfhost/typechecker/` (đối chiếu 154/155 ca với C++; ca lệch `test_ref_mutation` do C++ dừng ở pass ownership trước), ownership thường `normal_ownership.veldanava` và heap `heap_ownership.veldanava` (158/158 khớp, kèm ca tự viết) |
| 4 | Sinh mã native (`native_codegen.cpp`) và ghi ELF | Gen khớp từng byte 24/24 ca `tests/native` (ELF và đầu ra). Driver `cg_main` đã đủ chuỗi: lex → parse → sanction → ownership thường → heap → typecheck → sinh mã → ELF. `errcmp.py`: 150/175 ca khớp mã thoát `main.cpp` (và ELF) trên `tests/negative`, `tests/ownership`, `tests/native_errors`, `tests/positive`, `tests/native`; 25 ca còn lệch (xem mục giai đoạn 4). Còn khoảng cách đã biết: xem mục giai đoạn 4 bên dưới |
| 5 | Biên dịch chính trình biên dịch Veldanava bằng bản native Veldanava | Chưa bắt đầu (điều kiện: mục 4 còn khoảng cách bên dưới) |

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
- Kiểm tra Sanction duyệt cả thân hàm (`genesis invoke`), phép toán và lời gọi trong
  điều kiện `verdict`, `endure`, `recognition`. Đã đối chiếu với C++ trên các tệp probe.
- `genesis invoke` lồng trong `verdict`, `endure`, `fate` cũng phải có `Sanc_invoke`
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

## Giai đoạn 4: trạng thái và khoảng cách đã biết

Kiểm chứng (từ gốc repo, cần `VELDANC`):

- `build_gen.py /tmp/gen/cg.veldanava` rồi `check_gen.py /tmp/gen/cg.veldanava.bin`: 24/24 ca
  `tests/native` khớp ELF C++ từng byte và đầu ra với `.expected`.
- `make_elf_case.py`, `check_blocks.py`: khối `Asm`, runtime và bộ ghi ELF khớp từng byte.
- Mã thoát của `cg_main` so với `veldanc --native`: lỗi cú pháp, ownership, kiểu và sanction khớp ở
  hầu hết ca; riêng `negative/test_option_unwrap_none` C++ trả 0 còn bản tự host trả 1 (xem dưới).

Phần đã port trong `cg_core.veldanava`: số học 32/64 bit, so sánh, logic, hàm người dùng, biến cục bộ
và toàn cục (vô hướng, con trỏ, mảng literal), mảng cục bộ tĩnh và động (tham số, lời gọi trả mảng),
`len`, con trỏ `ptr` (`&`, `*`, số học, kiểm tra truy cập, kiểm tra độ sâu phạm vi), heap
(`bare_genesis`, `primordial_release`, `genesis_memory`, `spatial_measure`, `manifest`, `akashic_read/write`),
`revelation` (in, `receive_line`, `read_archive`, `inscribe_archive`, `inscribe_bytes`, `inscribe_heap`),
chuỗi (`chain<->*`, `origin_integer<->to_inscription`), `invocation_count`, `invocation_arguments`, `labs`.

Khoảng cách đã biết (bản tự host báo `NATIVE ERROR` thay vì sinh mã sai):

- Hàm thân của `Incorporate math` (`abs`, `min`, `max`, `floor`, `ceil`, `sqrt`, `pow`, `sin`, `cos`, `tan`)
  chưa được phát mã. C++ nạp các hàm này (kể cả khi không gọi). Bản tự host báo lỗi khi gặp
  `Incorporate math` thay vì bỏ qua; trước đây `test_incorporate` sinh ELF thiếu hàm và trả 0.
- `labs`: cả C++ lẫn bản tự host đều từ chối `labs(...)` khi không khai báo `genesis foreign`; ca
  `test_extern_labs` (có khai báo) được coi là intrinsic ở cả hai. Không còn lệch.
- Chưa có: `recognition`/Option/Result, lớp và struct, `print` với kiểu khác số/chuỗi, f-string,
  nối chuỗi bằng `+`, mảng `origin_integer64`, khai báo top-level ngoài biến/hàm, một số lệnh
  (`initialize_heaven`, `sanction` có hàm trong thân), `math<->tan`.
- `negative/test_option_unwrap_none` và `native_errors/runtime_tan90`: C++ trả 0, bản tự host báo
  `NATIVE ERROR` (thiếu Option/Result và `math<->tan`).
- `selfhost/native/errcmp.py` (`VELDANC=… GEN=cg.veldanava.bin`): 150 ca khớp mã thoát (và ELF khi cả hai
  thành công); 25 ca lệch, tất cả là "C++ biên dịch được, bản tự host báo chưa hỗ trợ": 23 ca trong
  `tests/positive` cộng 2 ca trên. Không còn ca nào sinh ELF khác C++ khi cả hai thành công.

Trạng thái: giai đoạn 4 CHƯA hoàn thành. Phần còn lại là port 25 ca trên.

Ghi chú:
- `cg_fail` ghi đè thông báo lỗi trước đó, nên thông báo cuối có thể không phải lỗi gốc.
- Typechecker (`tc_infer.veldanava`) có bộ đếm `tc_nerr` để driver thoát mã 1 khi có lỗi kiểu.
- Ownership và typechecker dùng chung vùng bộ nhớ (`NO_*`, `HO_*` và `TXA` gối nhau). Thứ tự chạy phải
  là ownership trước, rồi mới `tc_text_init`; `cg_main` đã làm đúng thứ tự này.
- `cg_main` và `build_gen.py` nằm trong `native/`; tệp ghép ra ngoài repo (`/tmp/gen`).
