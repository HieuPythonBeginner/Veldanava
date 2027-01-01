# TODO

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ. Các mục nhắc `genesis`, `let`, `func`, `print`, `range` và `->+<-` là cú pháp đã bỏ. Cú pháp hiện tại: [QUICKSTART.md](docs/QUICKSTART.md), [LANGUAGE_RULES.md](docs/LANGUAGE_RULES.md), [KEYWORDS.md](docs/KEYWORDS.md).

## Completed

- Parser accepts uppercase `Sanction`.
- Parser accepts flat `Sanction` entries:
  ```text
  Sanction:
      plus;
      myfunc();
      myclass();
  ;
  ```
- Parser rejects sectioned `Sanction` syntax:
  ```text
  Sanction:
      operators:
          plus;
      funcs:
          myfunc();
      oop:
          myclass();
  ;
  ```
- Duplicate sanction names are rejected within the same shape. `plus;` and `plus();` are allowed because they are different shapes.
- Lexer keyword mappings were fixed for `and`, `or`, `not`, and `nextlaw`.
- Codegen now supports `and`, `or`, and `not` boolean-style expressions.
- `nextlaw` is fully implemented with codegen, AST, and parser support.
- Legacy tests were migrated to current syntax; full `tests/*.veldanava` suite passes.
- `if (cond):` and `while (cond):` are rejected; use `if cond:` and `while cond:`.
- Docs updated to current syntax.
- Real class/struct backend is implemented for field layout, field access, constructors, and methods.
- Pointer/reference support is implemented across lexer/parser/AST, typechecker, ownership checks, and native codegen.

## Remaining

- Không còn mục nào. Ca legacy đã chuyển sang cú pháp hiện tại; ca duy nhất còn tiền tố `genesis` là `tests/negative/genesis_prefix_toplevel`, cố ý dùng để kiểm lỗi.

## System language foundation gaps

Implement these missing basics before treating Veldanava as a real system language:

1. ~~Real assignment expressions~~ ✅ COMPLETE
   - Assignment parsing implemented in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - AST/codegen support added in `Veldanava/compiler/src/frontend/ast/ast.h` and `Veldanava/compiler/src/backend/native/native_codegen.cpp`.
   - `assignment()` now properly parses `=` and creates `BinaryExprNode` with `BinaryOp::Assign`.

2. ~~Complete `nextlaw` codegen~~ ✅ COMPLETE
   - `elif_chain` is fully implemented in `Veldanava/compiler/src/backend/native/native_codegen.cpp`.
   - Parser already stores `elif_chain` in `Veldanava/compiler/src/frontend/ast/ast.h`.
   - Codegen properly processes nextlaw conditions with condition jumps and body generation.

3. ~~Array and slice support~~ ✅ COMPLETE
   - `ArrayLit` and `IndexExpr` AST nodes added in `Veldanava/compiler/src/frontend/ast/ast.h`.
   - Lexer token support (`LBracket`/`RBracket`) and parser support for array literals and index expressions in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - Codegen emits `ARR_NEW`, `ARR_GET`, `ARR_SET`, `ARR_LEN` opcodes in `Veldanava/compiler/src/backend/native/native_codegen.cpp`.
   - Mảng được cấp phát, đọc/ghi và lấy độ dài trong `Veldanava/compiler/src/backend/native/native_codegen.cpp`.
   - Type syntax `T[]` (viết `establish` trần và khai báo quyền trong `Sanction:`), index assignment `arr[i] = v`, builtin `len(arr)`.
   - Out-of-bounds reads/writes are runtime errors (no silent 0 / ignored write). Array length is read from the size register (`ARR_NEW`).
   - Tests: `tests/positive/test_array_basic.veldanava`, `tests/negative/array_*.veldanava`, `index_non_array`, `len_non_array`.

4. ~~Real `char` literal support~~ ✅ COMPLETE
   - `scan_string()` in `Veldanava/compiler/src/frontend/lexer/lexer.cpp` now returns `TokenType::CharLit` for single-quoted literals.
   - Parser creates `LiteralNode` with `LiteralKind::Char` in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - Codegen already handled `LiteralKind::Char` in `Veldanava/compiler/src/backend/native/native_codegen.cpp`.

5. Compound assignment and increment operators ✅ COMPLETE
    - Added `+=`, `-=`, `*=`, `/=`, `%=`, `++`, `--` support.
    - Main files: `Veldanava/compiler/src/frontend/lexer/lexer.cpp`, `Veldanava/compiler/src/frontend/lexer/token.h`, `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/native/native_codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

6. Bitwise operators ✅ COMPLETE
    - Added `&`, `|`, `^`, `~`, `<<`, `>>` without breaking logical `and` / `or` / `not`.
    - Main files: `Veldanava/compiler/src/frontend/lexer/lexer.cpp`, `Veldanava/compiler/src/frontend/lexer/token.h`, `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/native/native_codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

7. `switch` / `match` ✅ COMPLETE
    - Parser, AST, codegen, typechecker, ownership, and sanctions support added.
    - Main files: `Veldanava/compiler/src/frontend/lexer/token.h`, `Veldanava/compiler/src/frontend/lexer/keyword_table.h`, `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/native/native_codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

8. Const correctness ✅ COMPLETE
    - `const` declarations are enforced against mutation in the typechecker (`mark_mutation`) and ownership modules.
    - Main files: `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

9. Real module system ✅ COMPLETE
    - Replaced minimal `Incorporate` behavior with namespace/export/selective rules.
    - Two forms: `Incorporate IDENT;` (whole) and `Incorporate IDENT only IDENT (, IDENT)*;` (selective).
    - Call sites use `module::name`; typechecker and codegen resolve qualified names and reject symbols not incorporated.
    - Main files: `Veldanava/compiler/src/frontend/module/module_loader.cpp`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/native/native_codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `modules/`.

10. Correct typechecker
    - Make identifier type inference return variable/type info, not identifier names.
    - Add function signature lookup and real call type checking.
    - Main files: `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.h`, `Veldanava/compiler/src/frontend/ast/ast.h`.

11. Error/result/option model ✅ COMPLETE
    - `Option<T>` (`some`, `none`, `is_some`, `is_none`, `unwrap`, `unwrap_or`) và `Result<T, E>` (`ok`, `err`, `is_ok`, `is_err`, `unwrap_ok`, `unwrap_err`) là enum builtin; giá trị là mảng nội bộ `[tag, value]`.
    - `unwrap` trên None / `unwrap_ok` trên Err là runtime error. `panic` có sẵn.
    - Runtime: native (`Veldanava/compiler/src/backend/native/native_codegen.cpp`). Typechecker: `type_enum_builtin`.
    - Test: `tests/positive/test_option_result.veldanava`, `tests/negative/test_option_unwrap_none.veldanava`.
    - Main files: `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

13. Stronger ownership and borrow checking ✅ COMPLETE (phạm vi hiện tại)
    - `ref` giữ borrow chia sẻ theo scope; borrow được giải phóng khi thoát scope.
    - Ghi trực tiếp vào biến đang bị `ref` giữ bị chặn; ghi qua `*p` vào `ref` immutable bị chặn.
    - Pass ownership nay cũng kiểm tra code top-level (trước đây bị bỏ qua).
    - `spatial_link_core_to T` là con trỏ thô, không khóa.
    - Added const variable mutation rejection in ownership module.
    - Tests: `tests/negative/test_ref_assign_while_borrowed*.veldanava`, `tests/positive/test_ref_scope_release.veldanava`.
    - Main files: `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

14. Runtime memory model — partially implemented (handle-based)
    - Thiết kế ban đầu: cấp phát bằng handle. Nay đã thay bằng `bare_genesis` / `primordial_release` (con trỏ native, xem mục Native backend); các builtin cũ đã bỏ.
    - Khối có trạng thái: double free, use-after-free, handle không hợp lệ đều là runtime error.
    - Khối còn sống khi kết thúc chương trình được cảnh báo `[WARNING] ... leak`.
    - Quản lý bộ nhớ: KHÔNG dùng GC; đã có kiểm tra ownership tĩnh (`heap_ownership.cpp`, xem mục Native backend).
    - Chưa có: con trỏ tới phần tử heap (mảng/ô nhớ), ownership không theo dõi con trỏ trong struct/mảng.
    - Tests: `tests/positive/test_heap_mem.veldanava`, `tests/negative/test_heap_*.veldanava`.
    - Memory block management with `add_memory_block`, `free_memory_block`, `get_memory_block`.
    - Main files: `Veldanava/compiler/src/backend/native/native_codegen.cpp`, `Veldanava/compiler/src/main.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

15. FFI / `foreign` / C ABI — partially implemented (Linux x86-64; Windows x64 qua bảng hàm)
    - Khai báo: `Omniversal_Providence foreign invoke labs(v: origin_integer32) -> origin_integer32;` (không có thân). Native tự sinh bảng import ELF (PT_INTERP, `.dynsym`), không dùng `dlsym`. 
    - Số tham số: không giới hạn (đối số thứ 7 trở đi đi qua stack theo SysV; kiểm bằng `tests/native_ffi/ffi_many_args`, thư viện phụ nạp bằng LD_PRELOAD). Kiểu `origin_integer32`/`origin_integer64`/`origin_unsigned32`/`origin_unsigned64`/`judgment`; trả về kiểu nguyên hoặc `nihility`. Windows x64: hàm trong bảng nội bộ (abs, labs, llabs, putchar, rand, srand, fflush, getpid→`_getpid`, htonl, setsockopt, MulDiv khi khai báo DLL); hàm khác không khai báo DLL báo lỗi biên dịch; `foreign "tên.dll"` import trực tiếp từ DLL đó. Đối số Win64: 4 đầu ở rcx/rdx/r8/r9, shadow space 32 byte, đối số 5 trở đi trên stack. Mỗi lời gọi C và lúc thoát đều `fflush(NULL)`.
    - Ownership: foreign không nhận và không trả con trỏ `spatial_link_core_to`, nên không tham gia kiểm tra ownership (không rò rỉ, không double free qua FFI).
    - Test: `tests/positive/test_extern_labs.veldanava`, `tests/negative/test_extern_bad_type.veldanava`.
    - Main files: `Veldanava/compiler/src/backend/native/native_codegen.cpp`, `Veldanava/compiler/src/main.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

## Native backend (x86-64 Linux) — đang làm

Đường dịch: `veldanc file.veldanava --native -o out` sinh machine code trực tiếp từ AST (không assembler, không linker ngoài). Mã nằm ở `Veldanava/compiler/src/backend/native/native_codegen.cpp`. Chạy không cần `--native` thì biên dịch ra tệp tạm bằng cùng backend native rồi chạy ngay (Linux x86-64 và Windows x64). Đã bỏ VM.

Đã có:
- `origin_integer32`, `judgment`, phép toán số học, so sánh, bit, dịch bit, `and`/`or`/`not` (có short-circuit).
- `establish`, gán, gán ghép (`+=`...), `verdict`/`nextlaw`/`otherwise`, `endure`, `absolute_severance`, `cycle_shift`, `deliverance`.
- Hàm người dùng có tham số, đệ quy, gọi chéo (đã kiểm tra độ sâu 100000).
- `revelation(...)` với số và chuỗi literal (`print` là cú pháp cũ).
- Con trỏ `spatial_link_core_to origin_integer32`: `&x` (biến cục bộ), `*p` đọc/ghi, số học `p + i` / `p - i` (đơn vị là `origin_integer32`).
- Heap địa chỉ thô: `bare_genesis(n)` và `primordial_release(p)` (khối trả về danh sách trống; các trang trọn vẹn bên trong khối được trả về hệ điều hành: Linux `madvise(MADV_DONTNEED)`, Windows `VirtualAlloc(MEM_RESET)`; không munmap). Lỗi: kích thước <= 0, hết bộ nhớ, chia cho 0, free con trỏ không phải khối đang sống (double free).
- Mỗi khối heap có header 32 byte (lo, hi, tổng kích thước, gen 16 bit) để `primordial_release` kiểm tra double free và con trỏ sai.
- `-2147483648` là literal hợp lệ (chỉ ngay sau dấu trừ). `INT_MIN / -1` wrap về `INT_MIN`, không crash.
- `origin_integer64` 64 bit: `establish origin_integer64 x = 5;` (`origin_integer32` → `origin_integer64` là mở rộng), hằng ngoài dải `origin_integer32` có kiểu `origin_integer64`, phép số học 64 bit không bị cắt. `origin_integer64` → `origin_integer32` bị từ chối lúc biên dịch (không mất dữ liệu ngầm).
- Gọi hàm định nghĩa sau (forward call) hoạt động.
- Biến toàn cục (top-level `establish`) đọc và ghi được từ mọi hàm. Native dùng BSS.
- `traverse x belong domain_span(n)` và `switch`/`case`/`default` (không fallthrough, `break` thoát switch, `continue` vào vòng lặp bao ngoài) trong native.
- Mảng `array[origin_integer32]` cục bộ khởi tạo bằng literal (độ dài cố định): `a[i]` đọc/ghi, `cardinality(a)`, kiểm tra biên lúc chạy. Native hỗ trợ mảng cục bộ, mảng toàn cục và tham số mảng (xem `tests/native/global_array_ptr`, `tests/native/i64_array_param`).
- Không được trả về `&x` với `x` là biến cục bộ (bắt cả dạng trực tiếp và gián tiếp qua biến con trỏ).
- `break`/`continue` ngoài vòng lặp là lỗi biên dịch.
- Test: `tests/native/*.veldanava` (+ `.expected`), `tests/native_errors/` (lỗi biên dịch và lỗi chạy), `tests/native_test.py` (đã nối vào ctest).

Đã kiểm thêm: tự bootstrap (`selfhost/native/bootstrap.sh`, điểm cố định G1 == G2 == G3, xem `selfhost/README.md`); Windows x64 qua `--target windows-x64` (PE32+; kiểm bằng mô phỏng Unicorn trong `tests/windows_test.py`, và CHẠY THẬT trên runner Windows trong `.github/workflows/windows-native.yml`: MSYS2/MinGW build `veldanc.exe`, `tests/windows_native_run.py` chạy các `.exe` trực tiếp, 64/64 ca đạt); kiểu `origin_unsigned32`/`origin_unsigned64`; lớp (`genus`) và `Incorporate` module.

Chưa có (theo thứ tự ưu tiên):
- Quản lý bộ nhớ: KHÔNG dùng GC. Quản lý theo ownership, kiểm tra tĩnh tại `Veldanava/compiler/src/middle/ownership/heap_ownership.cpp` (chạy cho native):
    - Con trỏ sở hữu: biến `spatial_link_core_to T` nhận giá trị từ `bare_genesis(...)`, từ biến sở hữu khác (move), hoặc từ hàm trả về con trỏ sở hữu. Tham số `spatial_link_core_to T` là mượn: dùng được, không free.
    - `establish spatial_link_core_to T q = p;` và `q = p;` là move: `p` không dùng lại được.
    - `primordial_release(p)` chỉ nhận biến sở hữu (hoặc `0`). Sau đó `p` đã free.
    - `return p;` chuyển quyền. Hàm có return trả về con trỏ sở hữu thì mọi return con trỏ của hàm đó phải trả về con trỏ sở hữu.
    - Sở hữu còn sống khi ra khỏi phạm vi (kể cả return/break/continue) là lỗi rò rỉ. Không free ngầm.
    - Con trỏ sở hữu không được để trong biểu thức tạm (phải gán vào biến).
    - Nhánh if/switch và thoát vòng lặp phải cho cùng trạng thái cho mọi biến ngoài. Thân vòng lặp và continue phải trả về đúng trạng thái lúc vào.
    - Giới hạn đã biết: theo dõi biến cục bộ, tham số, và trường con trỏ `biến.trường` của biến kiểu lớp (genus/composaggregate) có trường `spatial_link_core_to`. Struct có trường con trỏ không được sao chép nguyên giá trị (gán `g = h`, truyền `f(h)`, khai báo từ biến khác đều bị từ chối vì nhân đôi quyền sở hữu).
    - Đã kiểm: ghi con trỏ sở hữu vào phần tử mảng (`arr[i] = p`) bị từ chối tĩnh (`tests/ownership/store_owned_in_array`), nên không có lỗ hổng an toàn ở đây.
    - Trường con trỏ trong struct (đã làm): native lưu con trỏ 16 byte (địa chỉ + mô tả vùng), layout theo byte; ownership theo dõi `biến.trường` (move khi gán/truyền, double free, rò rỉ, ghi đè khi đang sở hữu, escape phạm vi). Kiểm: `tests/ownership/struct_field_*`, `tests/native/struct_ptr_field`, `tests/native_errors/struct_field_escape`; C++ và tự host (G2) khớp thông báo.
    - Mảng con trỏ và con trỏ tới con trỏ KHÔNG có trong ngôn ngữ: typechecker/native từ chối `array[spatial_link_core_to ...]`, `spatial_link_core_to spatial_link_core_to T` không parse được, ô nhớ chỉ chứa số nguyên. Vì vậy ghi con trỏ sở hữu vào vị trí lưu trữ luôn bị từ chối tĩnh. Trường struct kiểu struct lồng nhau (`a.b.p`) cũng chưa được native hỗ trợ (`trường 'in' kiểu 'Inner' chưa được hỗ trợ`), nên mục này đóng.
    - Phạm vi con trỏ: con trỏ tới biến hoặc phần tử mảng khai báo trong khối trong không được gán ra biến khai báo ở khối ngoài (`escape_scope`). Return con trỏ tới bộ nhớ cục bộ, kể cả gián tiếp qua biến `ptr`, bị từ chối. Quy tắc bảo thủ: `&a[i]` và biểu thức phức tạp được coi là trỏ vào phạm vi hiện tại.
    - Test: `tests/ownership/*.veldanava` (`tests/ownership_test.py`, đã nối vào ctest), `tests/native/heap_ownership_ok.veldanava`.
- Con trỏ tới phần tử mảng (`&a[i]`): ĐÃ CÓ trong native (địa chỉ thật). Truyền vào hàm `spatial_link_core_to origin_integer32`, `*p op= v`, số học `p ± n` đều đã kiểm thử (`tests/native/elem_ptr_*`, `tests/positive/test_elem_ptr_param`).
- Con trỏ native là "mập" 2 từ (địa chỉ + mô tả vùng hợp lệ {lo, hi}): mọi lần đọc/ghi qua con trỏ được kiểm biên và báo lỗi "out of bounds" (kể cả `*(p+5)`, `p-3`, con trỏ heap ra ngoài khối). Mô tả nằm trong khung (mảng cục bộ, `&x`, tham số mảng), trong BSS (mảng toàn cục) hoặc trong header heap (`bare_genesis`, header 32 byte). Con trỏ null (chưa khởi tạo) báo lỗi. Test: `tests/native_errors/runtime_*ptr*`, `tests/native/fat_ptr_mix`.
- Đã làm: hiệu hai con trỏ cùng vùng (native kiểm tra mô tả; khác vùng báo lỗi lúc chạy). Con trỏ toàn cục (chỉ trỏ vào mảng toàn cục). Mảng trả về từ hàm (chỉ mảng toàn cục hoặc lời gọi khác; `establish origin_integer32[] b = f();`).
- Use-after-free qua alias (đọc/ghi con trỏ sau `primordial_release`, kể cả khi khối đã được `bare_genesis` cấp lại): ĐÃ SỬA trên cả ba đích (Linux, baremetal-x64, windows-x64). Header được dùng lại qua danh sách header trống, kèm mã sinh 16 bit (`gen`, bit 48..63 của con trỏ, tăng mỗi lần cấp lại, lưu ở +24 của header). Con trỏ cũ trỏ tới header đã cấp cho khối khác báo "use after free" qua gen; header chưa cấp lại vẫn có lo = 1. Giới hạn đã chấp nhận: 65 536 lần cấp lại cùng một header (gen vòng 1..65535) trước khi một con trỏ cũ có thể khớp gen lại. Kiểm: `tests/native_errors/runtime_uaf_*`, `tests/native/heap_header_reuse_40m` (40 triệu lần cấp/giải phóng, vượt vùng header Linux 1 GiB nên chỉ chạy được nhờ tái dùng), `tests/baremetal_test.py`, `tests/windows_test.py`.
- Native: `traverse` nhận `traverse i belong domain_span(n)` hoặc `domain_span(lo, hi)`. `traverse x belong arr` ĐÃ HỖ TRỢ (C++ và G2, `tests/native/traverse_array_ok`); `domain_span(lo, hi)` ĐÃ HỖ TRỢ (C++ và G2, `tests/native/domain_span_range_ok`; ca lỗi `tests/negative/domain_span_three_args`). `cardinality(f())` và `g(f())` (mảng trả về làm giá trị tạm) ĐÃ HỖ TRỢ: `tests/native/array_call_value_ok`. Con trỏ toàn cục chỉ nhận địa chỉ phần tử mảng toàn cục (không sở hữu).
- Ownership phần tử mảng (`arr[i]`): mượn phần tử (`bond r = &a[i]`) khóa ghi vào mảng gốc (kể cả tham số và mảng toàn cục); gán lại mảng khi đang mượn bị chặn; con trỏ thô `&a[i]` không khóa (thiết kế có sẵn, `escape_scope` vẫn chặn thoát phạm vi). Kiểm: `tests/ownership/index_borrow_*`.
- Trường lớp khi biên dịch native chỉ hỗ trợ `origin_integer32` (xem `docs/KEYWORDS.md` mục 14).
- Pool heap: ĐÃ LÀM trên cả ba đích, cùng một bộ cấp phát: cỡ dữ liệu làm tròn 16 byte; danh sách trống theo thứ tự địa chỉ, first-fit, cắt phần dư (>= 16 byte), gộp khối liền kề khi giải phóng. Vùng: Linux 3 GiB dữ liệu + 1 GiB header; baremetal 16 MiB dữ liệu + 16 MiB header; Windows 256 MiB dữ liệu + 64 MiB header (mỗi vùng một lần, không còn VirtualAlloc/VirtualFree theo từng khối; trước đây mỗi `bare_genesis` là một VirtualAlloc tối thiểu 4 KB). Header dùng lại qua danh sách header trống, có gen 16 bit (xem mục use-after-free). Trước đây tái dùng header bị bỏ vì con trỏ không mang thế hệ: khi header được cấp lại đúng địa chỉ dữ liệu cũ, con trỏ đã giải phóng vượt qua kiểm `lo == rax` (ca `tests/native_errors/runtime_uaf_reuse` sẽ mất lỗi use after free; chưa thử bằng prototype). Muốn tăng số lần cấp cần đổi biểu diễn con trỏ (ví dụ mã sinh (generation) trong con trỏ), không chỉ tái dùng header. Kiểm: `tests/native/heap_pool_grow_ok`, `tests/native/heap_coalesce_ok`, `tests/native/heap_reuse_ok` (cả ba đích). Trả trang về hệ điều hành: Linux và Windows trả các trang trọn vẹn của khối khi `primordial_release` (địa chỉ không đổi, đọc lại trang được số 0 trên Linux); baremetal không có hệ điều hành nên không trả. Kiểm: `tests/native_rss_test.py` (Linux, đo VmRSS: giảm ~256 MiB sau khi giải phóng 1 GiB đã chạm), `tests/windows_test.py` (Unicorn, `MEM_RESET` ghi mẫu 0xAB). Giới hạn: vùng bump dữ liệu không thu hồi phần đã chia mảnh (Windows 256 MiB, baremetal 16 MiB; trước đây Windows không có trần tổng); header được dùng lại (gen 16 bit) nên số lần cấp không bị giới hạn bởi vùng header. ĐÃ LÀM (mục 6): compaction cho arena cấp theo handle, module `modules/compact_heap.veldanava` (`arena_init`, `reserve`, `release`, `read`, `write`, `compact`, `largest_gap`, `faults`): reserve thử dồn mảnh trước khi trả -1; mọi truy cập qua handle nên dữ liệu giữ nguyên khi khối được dời. Giới hạn: con trỏ thô từ `bare_genesis` trực tiếp KHÔNG được dời (mã người dùng có thể giữ địa chỉ đó), nên pool heap của runtime vẫn chưa có compaction; chỉ khối của compact_heap được dồn. Kiểm: `tests/native/compact_heap_ok` (C++ và G2 khớp từng byte, `check_gen`; chạy đúng trên mô phỏng Windows).
- Từ `genesis` còn lại trong mã (token trong `keyword_table.h`, nhận diện `genesis:` trong `module_loader.cpp`, `genesis_keywords` trong `ast.h`, thông báo "tiền tố 'genesis' đã bỏ" trong `parser.cpp`): CHỦ Ý giữ để từ chối tiền tố cũ, không phải cú pháp hiện hành. Không đổi tên thêm.
- Kiểu số thực `astral_float32` và `astral_float64` khi biên dịch native: ĐÃ CÓ biến cục bộ, toàn cục, tham số, giá trị trả về, gán, `+ - * /`, so sánh (`NaN` đúng chuẩn IEEE), phủ định, literal (mặc định f64, f32 khi đích là f32). `revelation`/`akashic_record` in số thực với 6 chữ số thập phân (làm tròn nửa ra xa 0; `nan`, `inf`, `-inf`; |x| ≥ 2^63 báo lỗi lúc chạy). ĐÃ LÀM: biểu thức chỉ gồm literal số thực (`1.0 + 2.0`, `-(0.5 * 3.0)`) gán vào đích astral_float32 được tính bằng số học f32 (khai báo, gán, return, đối số hàm và method, khởi tạo toàn cục); đích f64 giữ nguyên f64. Kiểm: `tests/native/float_expr_f32`, `tests/native_errors/float_expr_f32_range`. ĐÃ LÀM: bộ sinh mã tự chủ có số thực (`selfhost/native/cg_float.veldanava`), khớp từng byte với C++ trên `tests/native`; không còn trong KNOWN_GAPS. ĐÃ LÀM: ép kiểu số nguyên ↔ số thực bằng `to_float64`/`to_float32`/`to_integer32`/`to_integer64` (C++ và tự host; kiểm `tests/native/cast_int_float_ok`, `tests/native_errors/cast_integer64_range`, `cast_float_arg_type`). ĐÃ LÀM: (a) in theo dạng round-trip (chính xác từng bit, kiểu Ryu) qua module `float_text` (`float_text<->reveal_exact`, `reveal_exact32`; Burger–Dybvig với bignum viết bằng Veldanava; biên dịch cùng một nguồn bởi C++ và tự host, ca `tests/native/float_exact_print`, đối chiếu với `repr` của Python). Không đổi `revelation` (vẫn 6 chữ số, theo đặc tả).
- FFI (`foreign`) trên Windows x64: ĐÃ CÓ cho hàm trong bảng nội bộ (ucrtbase.dll, ws2_32.dll), kiểm bằng mô phỏng (tests/windows_test.py); chạy thật trên Windows qua tests/windows_native_run.py trong CI. ĐÃ LÀM: (e) `putchar(10)` ra `\n`: chương trình có `foreign` trên Windows gọi `_setmode(1, _O_BINARY)` trước `main` (chế độ binary, khớp `revelation`); ca `tests/native_ffi_windows/ffi_win_putchar_newline` (chưa xác nhận trên Windows thật; chờ CI). ĐÃ LÀM: (c) đối số thứ 5 trở đi: thêm `setsockopt` (ws2_32, 5 đối số) vào bảng; ca thật `tests/native_ffi_windows/ffi_win_setsockopt` (kết quả -1; chưa xác nhận trên Windows thật, chờ CI), ca chỉ mô phỏng `tests/native_ffi_windows_mock/ffi_win_args5` kiểm đối số 5 đi đúng vị trí [rsp+32]. ĐÃ LÀM: (a) cú pháp khai báo DLL `foreign "tên.dll"` trong C++ và tự host (`tests/native_ffi/ffi_dll_syntax`, `tests/native_ffi_windows/ffi_win_dll_syntax`); (b) hàm ngoài bảng import PE theo DLL khai báo (`tests/native_ffi_windows/ffi_win_outside_table`, kiểm mô phỏng và CI Windows thật; chờ xác nhận trên Windows thật). (d) selfhost có cổng Windows. ĐÃ CÓ: bộ ghi PE `selfhost/native/pe_writer.veldanava` (port của `build_pe_x64`, khớp từng byte với C++ trên ca mẫu gồm 4 tham chiếu IAT và 3 DLL; bundle bootstrap G1 == G2 == G3 vẫn đạt). ĐÃ CÓ TRONG BỘ TỰ HOST (commit e1b3b93, Linux không đổi: 71/71 ca byte-giống, bootstrap OK): cờ `--target windows-x64` (CLI `src --native --target windows-x64 -o out`, cú pháp cũ `src out` giữ nguyên); `native/cg_win.veldanava` (routine write/read/exit/mmap/munmap/madvise/open/close/lseek Win64, `emit_win_argv`, BSS Windows); 29 điểm syscall đã đi qua `cg_sys_insn`; `cg_finish_pad` đệm 0x1000; import kernel32 slot 0..9 (`cg_win_imports`); ghi PE qua `pe_build`. ĐÃ LÀM (mục 5, bản tự host, commit cf26353 và sau đó): (i) heap Windows trong `cg_rt_win.veldanava` (sinh bởi `gen_runtime.py`, khớp từng byte với C++; tự host không còn phát biến thể Linux); (ii) FFI Windows: `_setmode(1, _O_BINARY)` trong `_start` khi có `foreign`, `fflush(NULL)` trước mọi lời gọi C và lúc thoát (`cg_exit_flush`), slot fflush = 10, _setmode = 11, bảng `kWinFfi` (`cg_win_ffi_index`), `foreign "tên.dll"` (`cg_xlib_id`, `cg_win_ext_import`), lời gọi Win64 đủ mọi số đối số (`cg_win_call`); (iii) `check_gen` đích Windows: `CHECK_TARGET=windows-x64 check_gen.py` so PE từng byte với C++ trên 165 ca (khớp 165/165, chạy trong `bootstrap.sh`); `tests/windows_test.py` với VELDANC = G2: 91 ca đạt, 0 lỗi; hello và `test_argv_bytes` khớp C++ từng byte (`test_argv_bytes` cần gọi `invocation_count`/`invocation_arguments` qua `L_win_argv`, đã thêm). CHƯA LÀM: `tests/test_runner.py` với bản tự host. Chế độ chạy mặc định (biên dịch ra tệp tạm rồi chạy, như `std::system` trong `main.cpp`) cần tạo tiến trình; bản tự host hiện chỉ có `--native -o`, nên lệnh không kèm `--native` báo lỗi. Đây là tính năng chưa có, không thuộc phần Windows.

Giới hạn đã biết khác:
- Mảng cục bộ tối đa 4096 phần tử.
- `deliverance q;` với `establish spatial_link_core_to origin_integer32 q = &x;` (gián tiếp) bị chặn (`tests/negative/return_elem_indirect`).

## Veldanava Hybrid — ĐÃ BỎ

Chế độ Hybrid (`Veldanava/hybrid/`) đã gỡ khỏi repo; lịch sử còn trong git.
