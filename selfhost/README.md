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
| 4 | Sinh mã native (`native_codegen.cpp`) và ghi ELF | Đang làm: bộ ghi ELF, `Asm`, runtime khớp từng byte; `Gen` khớp 10/24 ca `tests/native` (hello, functions, control_flow, forward_call, i64_basic, i64_wide_ops, int_min_div, var_declaration, globals_loops, switch_in_loop). Còn 14 ca: mảng, con trỏ, heap, `read_line`, lớp |
| 5 | Biên dịch chính trình biên dịch Veldanava bằng bản native Veldanava | Chưa bắt đầu |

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

## Giai đoạn 4: điểm nghẽn đã biết

- Mốc kiểm tra: `veldanc tests/native/hello.veldanava --native -o hello` (C++) sinh tệp 1766 byte.
  Bản Veldanava phải sinh đúng từng byte đó.
- Bộ sinh mã C++ (`native_codegen.cpp`, 3019 dòng) và bộ ghi ELF (`native/include/vel/native/x64_elf.h`,
  113 dòng) đều cần được port.
- Điểm nghẽn: ghi tệp nhị phân cần một mảng `origin_integer32[]` có kích thước đúng bằng số byte. Mảng
  native chỉ tạo được từ literal `[..]` (kích thước cố định lúc biên dịch) hoặc từ lời gọi hàm trả về mảng
  (`declare_array`, `native_codegen.cpp` dòng 1046). Không có cách tạo mảng có kích thước lúc chạy, nên
  trình biên dịch Veldanava không ghi được ELF tùy kích thước. Giải pháp cần runtime mới (một builtin ghi
  byte từ vùng heap), mà ràng buộc hiện tại là chưa mở rộng runtime.

- Đã xử lý: thêm builtin `revelation<->inscribe_heap(path, h)` (VM, native, typechecker, module stub). Ghi
  mọi phần tử của khối heap `h` làm byte; phần tử ngoài 0..255 thì trả 0 và không ghi gì. Native dùng lại
  đường đóng gói của `inscribe_bytes` với base và độ dài lấy từ mô tả heap. Kiểm thử:
  `tests/native/heap_inscribe.veldanava` (VM và native cho cùng kết quả, `native_test.py` 43/0,
  `test_runner.py` 119/119, `cmp.py` 155 khớp và 1 lệch đã biết).
- Việc còn lại của giai đoạn 4: port `native_codegen.cpp` (3019 dòng) và `x64_elf.h` (113 dòng) sang
  Veldanava, rồi so từng byte với bản C++ trên `tests/native/*.veldanava`, bắt đầu từ `hello.veldanava`
  (1766 byte).

- Bộ ghi ELF: `selfhost/native/elf_writer.veldanava` (port của `x64_elf.h`). Kiểm chứng bằng
  `selfhost/native/make_elf_case.py`: lấy phần mã của một ELF do C++ sinh, dựng lại bằng Veldanava,
  so từng byte. Khớp với `hello` (1766), `functions` (2710), `arrays` (2481), `control_flow` (2545).
- Bộ sinh mã, theo từng khối (mỗi khối so với C++ từng byte bằng `selfhost/native/check_blocks.py`,
  cần `VELDANC=/đường/veldanc`):
  - `asm`: `cg_asm.veldanava` (port của class `Asm`, dòng 42–162). Khớp (121 byte), gồm nhãn,
    rel32, dữ liệu chuỗi, BSS, `imm64`, `write_stdout` với độ dài 0.
  - `rt`: `cg_rt.veldanava` (11 routine `emit_*`, theo thứ tự `Gen::run()`). Khớp (1128 byte).
    Tệp này được sinh tự động bởi `gen_runtime.py` từ `native_codegen.cpp`; không sửa tay.
  - `Gen` (đang làm): `cg_core.veldanava` có hàm (tham số vô hướng, `return`), biến cục bộ
    (`establish`, `vessel_of_creation`, `immutable`), gán và gán ghép (`+=`…), `verdict`/`nextlaw`/`otherwise`,
    `endure`, `break`/`continue`, so sánh, logic `alternity`/`conjunction`, toán tử một ngôi (`-`, `!`, `~`),
    số nguyên 32/64 bit, literal `veracious`/`fallacious`, lời gọi hàm người dùng và `revelation`.
    Biến toàn cục vô hướng, `traverse` (range), `fate`, `break`/`continue` có nhãn đúng.
    Chưa port: mảng, con trỏ (`&`, `*`, `++`, `--`), heap (`bare_genesis`, `primordial_release`),
    `read_line` và chuỗi, `recognition`, tham số kiểu con trỏ/mảng/lớp, lớp.
  - Trình biên dịch tự chủ: `cg_main.veldanava` (lex → parse → sanction → gen → ELF), ghép bằng
    `build_gen.py` (`VELDANC=… python3 selfhost/native/build_gen.py /tmp/gen/cg.veldanava`).
    Đối chiếu: `check_gen.py <cg.veldanava.bin>` so từng byte với C++ trên `tests/native/*.veldanava`.
    Ghi chú: `cg_fail` ghi đè thông báo lỗi trước đó, nên thông báo cuối có thể không phải lỗi gốc.
- Lưu ý: tệp `native/` ghép với tc_text và tc_chr (tc_gen). Chuỗi literal Veldanava giữ nguyên
  dạng thô (`\n` là hai ký tự), đúng với C++; ký tự xuống dòng trong bộ nhớ lấy bằng `tx_put(m, 10)`.
  Chương trình tự host biên dịch bằng `--native`, không qua VM (VM giới hạn 16 biến toàn cục).
