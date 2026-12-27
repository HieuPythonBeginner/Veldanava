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
- Pointer/reference support is implemented across lexer/parser/AST, typechecker, ownership checks, codegen, and VM.

## Remaining

- Không còn mục nào. Ca legacy đã chuyển sang cú pháp hiện tại; ca duy nhất còn tiền tố `genesis` là `tests/negative/genesis_prefix_toplevel`, cố ý dùng để kiểm lỗi.

## System language foundation gaps

Implement these missing basics before treating Veldanava as a real system language:

1. ~~Real assignment expressions~~ ✅ COMPLETE
   - Assignment parsing implemented in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - AST/codegen support added in `Veldanava/compiler/src/frontend/ast/ast.h` and `Veldanava/compiler/src/backend/codegen/codegen.cpp`.
   - `assignment()` now properly parses `=` and creates `BinaryExprNode` with `BinaryOp::Assign`.

2. ~~Complete `nextlaw` codegen~~ ✅ COMPLETE
   - `elif_chain` is fully implemented in `Veldanava/compiler/src/backend/codegen/codegen.cpp`.
   - Parser already stores `elif_chain` in `Veldanava/compiler/src/frontend/ast/ast.h`.
   - Codegen properly processes nextlaw conditions with condition jumps and body generation.

3. ~~Array and slice support~~ ✅ COMPLETE
   - `ArrayLit` and `IndexExpr` AST nodes added in `Veldanava/compiler/src/frontend/ast/ast.h`.
   - Lexer token support (`LBracket`/`RBracket`) and parser support for array literals and index expressions in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - Codegen emits `ARR_NEW`, `ARR_GET`, `ARR_SET`, `ARR_LEN` opcodes in `Veldanava/compiler/src/backend/codegen/codegen.cpp`.
   - VM runtime handles array allocation, get/set, and length in `Veldanava/compiler/src/backend/vm/vm.cpp`.
   - Type syntax `T[]` (cú pháp cũ: `genesis let i32[] arr = [1, 2, 3];`; nay viết `establish` trần và khai báo quyền trong `Sanction:`), index assignment `arr[i] = v`, builtin `len(arr)`.
   - Out-of-bounds reads/writes are runtime errors (no silent 0 / ignored write). Array length is read from the size register (`ARR_NEW`).
   - Tests: `tests/positive/test_array_basic.veldanava`, `tests/negative/array_*.veldanava`, `index_non_array`, `len_non_array`.

4. ~~Real `char` literal support~~ ✅ COMPLETE
   - `scan_string()` in `Veldanava/compiler/src/frontend/lexer/lexer.cpp` now returns `TokenType::CharLit` for single-quoted literals.
   - Parser creates `LiteralNode` with `LiteralKind::Char` in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - Codegen already handled `LiteralKind::Char` in `Veldanava/compiler/src/backend/codegen/codegen.cpp`.

5. Compound assignment and increment operators ✅ COMPLETE
    - Added `+=`, `-=`, `*=`, `/=`, `%=`, `++`, `--` support.
    - Main files: `Veldanava/compiler/src/frontend/lexer/lexer.cpp`, `Veldanava/compiler/src/frontend/lexer/token.h`, `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/codegen/codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

6. Bitwise operators ✅ COMPLETE
    - Added `&`, `|`, `^`, `~`, `<<`, `>>` without breaking logical `and` / `or` / `not`.
    - Main files: `Veldanava/compiler/src/frontend/lexer/lexer.cpp`, `Veldanava/compiler/src/frontend/lexer/token.h`, `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/codegen/codegen.cpp`, `Veldanava/compiler/src/backend/vm/instruction.h`, `Veldanava/compiler/src/backend/vm/vm.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

7. `switch` / `match` ✅ COMPLETE
    - Parser, AST, codegen, typechecker, ownership, and sanctions support added.
    - Main files: `Veldanava/compiler/src/frontend/lexer/token.h`, `Veldanava/compiler/src/frontend/lexer/keyword_table.h`, `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/codegen/codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

8. Const correctness ✅ COMPLETE
    - `const` declarations are enforced against mutation in the typechecker (`mark_mutation`) and ownership modules.
    - Main files: `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

9. Real module system ✅ COMPLETE
    - Replaced minimal `Incorporate` behavior with namespace/export/selective rules.
    - Two forms: `Incorporate IDENT;` (whole) and `Incorporate IDENT only IDENT (, IDENT)*;` (selective).
    - Call sites use `module::name`; typechecker and codegen resolve qualified names and reject symbols not incorporated.
    - Main files: `Veldanava/compiler/src/frontend/module/module_loader.cpp`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/codegen/codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `modules/`.

10. Correct typechecker
    - Make identifier type inference return variable/type info, not identifier names.
    - Add function signature lookup and real call type checking.
    - Main files: `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.h`, `Veldanava/compiler/src/frontend/ast/ast.h`.

11. Error/result/option model ✅ COMPLETE
    - `Option<T>` (`some`, `none`, `is_some`, `is_none`, `unwrap`, `unwrap_or`) và `Result<T, E>` (`ok`, `err`, `is_ok`, `is_err`, `unwrap_ok`, `unwrap_err`) là enum builtin; giá trị là mảng nội bộ `[tag, value]`.
    - `unwrap` trên None / `unwrap_ok` trên Err là runtime error. `panic` có sẵn.
    - Runtime: `Veldanava/compiler/src/backend/vm/natives.cpp`. Typechecker: `type_enum_builtin`.
    - Test: `tests/positive/test_option_result.veldanava`, `tests/negative/test_option_unwrap_none.veldanava`.
    - Main files: `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/backend/vm/vm.cpp`.

13. Stronger ownership and borrow checking ✅ COMPLETE (phạm vi hiện tại)
    - `ref` giữ borrow chia sẻ theo scope; borrow được giải phóng khi thoát scope.
    - Ghi trực tiếp vào biến đang bị `ref` giữ bị chặn; ghi qua `*p` vào `ref` immutable bị chặn.
    - Pass ownership nay cũng kiểm tra code top-level (trước đây bị bỏ qua).
    - `ptr` là con trỏ thô, không khóa.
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
    - Main files: `Veldanava/compiler/src/backend/vm/vm.h`, `Veldanava/compiler/src/backend/vm/vm.cpp`, `Veldanava/compiler/src/main.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

15. FFI / `extern` / C ABI — partially implemented (Linux x86-64)
    - `extern func f(a: i32, ...) -> i32;` (cú pháp cũ, có tiền tố `genesis`) không có thân; symbol được tra bằng `dlsym`. Nay từ khóa là `foreign`, viết trần và khai báo trong `Genesis:`.
    - Giới hạn: tối đa 6 tham số; kiểu `i32`/`i64`/`u32`/`u64`/`bool`; trả về kiểu nguyên hoặc `void`. Windows chưa hỗ trợ.
    - Ownership: extern không nhận và không trả `ptr`, nên không tham gia kiểm tra ownership (không rò rỉ, không double free qua FFI).
    - Test: `tests/positive/test_extern_labs.veldanava`, `tests/negative/test_extern_bad_type.veldanava`.
    - Native function registration via `register_function` in VM.
    - Main files: `Veldanava/compiler/src/backend/vm/vm.h`, `Veldanava/compiler/src/backend/vm/vm.cpp`, `Veldanava/compiler/src/main.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

## Native backend (x86-64 Linux) — đang làm

Đường dịch: `veldanc file.veldanava --native -o out` sinh machine code trực tiếp từ AST (không assembler, không linker ngoài). Mã nằm ở `Veldanava/compiler/src/backend/native/native_codegen.cpp`. Chạy không cần `--native` vẫn là VM như cũ.

Đã có:
- i32, bool, phép toán số học, so sánh, bit, dịch bit, `and`/`or`/`not` (có short-circuit).
- `establish` (cú pháp cũ: `let`/`genesis let`), gán, gán ghép (`+=`...), `verdict`/`nextlaw`/`otherwise`, `endure`, `absolute_severance`, `cycle_shift`, `deliverance`.
- Hàm người dùng có tham số, đệ quy, gọi chéo (đã kiểm tra độ sâu 100000).
- `revelation(...)` với số và chuỗi literal (cùng định dạng với VM; `print` là cú pháp cũ).
- Con trỏ `ptr i32`: `&x` (biến cục bộ), `*p` đọc/ghi, số học `p + i` / `p - i` (đơn vị là i32).
- Heap địa chỉ thô: `bare_genesis(n)` và `primordial_release(p)` (khối trả về danh sách trống; không munmap). Lỗi: kích thước <= 0, hết bộ nhớ, chia cho 0, free con trỏ không phải khối đang sống (double free).
- Mỗi khối heap có header 32 byte (lo, hi, tổng kích thước, khối kế tiếp) để `primordial_release` kiểm tra double free và con trỏ sai.
- `-2147483648` là literal hợp lệ (chỉ ngay sau dấu trừ). `INT_MIN / -1` wrap về `INT_MIN`, không crash.
- `i64` 64 bit: `establish origin_integer64 x = 5;` (i32 → i64 là mở rộng), hằng ngoài dải i32 có kiểu i64, phép số học i64 không bị cắt. i64 → i32 bị từ chối lúc biên dịch (không mất dữ liệu ngầm).
- Gọi hàm định nghĩa sau (forward call) hoạt động cho cả VM và native.
- Biến toàn cục (top-level `establish`; cú pháp cũ: `let`/`genesis let`) đọc và ghi được từ mọi hàm, cả VM và native. VM: 16 thanh ghi cuối (`kGlobalBase`), không bị RET khôi phục. Tối đa 16 biến toàn cục (VM), native dùng BSS.
- `traverse x belong domain_span(n)` và `switch`/`case`/`default` (không fallthrough, `break` thoát switch, `continue` vào vòng lặp bao ngoài) cho cả VM và native.
- Mảng `array[i32]` cục bộ khởi tạo bằng literal (độ dài cố định): `a[i]` đọc/ghi, `cardinality(a)`, kiểm tra biên lúc chạy. Native hỗ trợ mảng cục bộ, mảng toàn cục và tham số mảng (xem `tests/native/global_array_ptr`, `tests/native/i64_array_param`).
- Không được trả về `&x` với `x` là biến cục bộ (VM bắt dạng trực tiếp; native bắt cả dạng gián tiếp qua biến con trỏ).
- Sửa lỗi VM: `continue` trong `traverse` lặp vô hạn; `switch` làm mất giá trị điều kiện khi có `continue`/`break` trong case; `break` trong `switch` không thoát được switch.
- `break`/`continue` ngoài vòng lặp là lỗi biên dịch (VM và native).
- Test: `tests/native/*.veldanava` (+ `.expected`), `tests/native_errors/` (lỗi biên dịch và lỗi chạy), `tests/native_test.py` (đã nối vào ctest).

Đã kiểm thêm: tự bootstrap (`selfhost/native/bootstrap.sh`, điểm cố định G1 == G2 == G3, xem `selfhost/README.md`); Windows x64 qua `--target windows-x64` (PE32+, kiểm bằng mô phỏng Unicorn trong `tests/windows_test.py`, không chạy trên Windows thật); kiểu `u32`/`u64`; lớp (`genus`) và `Incorporate` module.

Chưa có (theo thứ tự ưu tiên):
- Quản lý bộ nhớ: KHÔNG dùng GC. Quản lý theo ownership, kiểm tra tĩnh tại `Veldanava/compiler/src/middle/ownership/heap_ownership.cpp` (chạy cho cả VM và native):
    - Con trỏ sở hữu: biến `ptr T` nhận giá trị từ `bare_genesis(...)`, từ biến sở hữu khác (move), hoặc từ hàm trả về con trỏ sở hữu. Tham số `ptr T` là mượn: dùng được, không free.
    - `establish spatial_link_core_to T q = p;` và `q = p;` là move: `p` không dùng lại được.
    - `primordial_release(p)` chỉ nhận biến sở hữu (hoặc `0`). Sau đó `p` đã free.
    - `return p;` chuyển quyền. Hàm có return trả về con trỏ sở hữu thì mọi return ptr của hàm đó phải trả về con trỏ sở hữu.
    - Sở hữu còn sống khi ra khỏi phạm vi (kể cả return/break/continue) là lỗi rò rỉ. Không free ngầm.
    - Con trỏ sở hữu không được để trong biểu thức tạm (phải gán vào biến).
    - Nhánh if/switch và thoát vòng lặp phải cho cùng trạng thái cho mọi biến ngoài. Thân vòng lặp và continue phải trả về đúng trạng thái lúc vào.
    - Giới hạn đã biết: theo dõi biến cục bộ, tham số, và trường con trỏ `biến.trường` của biến kiểu lớp (genus/composaggregate) có trường `spatial_link_core_to`. Struct có trường con trỏ không được sao chép nguyên giá trị (gán `g = h`, truyền `f(h)`, khai báo từ biến khác đều bị từ chối vì nhân đôi quyền sở hữu).
    - Đã kiểm: ghi con trỏ sở hữu vào phần tử mảng (`arr[i] = p`) bị từ chối tĩnh (`tests/ownership/store_owned_in_array`), nên không có lỗ hổng an toàn ở đây.
    - Trường con trỏ trong struct (đã làm): native lưu con trỏ 16 byte (địa chỉ + mô tả vùng), layout theo byte; ownership theo dõi `biến.trường` (move khi gán/truyền, double free, rò rỉ, ghi đè khi đang sở hữu, escape phạm vi). Kiểm: `tests/ownership/struct_field_*`, `tests/native/struct_ptr_field`, `tests/native_errors/struct_field_escape`; C++ và tự host (G2) khớp thông báo.
    - Mảng con trỏ và con trỏ tới con trỏ KHÔNG có trong ngôn ngữ: typechecker/native từ chối `array[spatial_link_core_to ...]`, `spatial_link_core_to spatial_link_core_to T` không parse được, ô nhớ chỉ chứa số nguyên. Vì vậy ghi con trỏ sở hữu vào vị trí lưu trữ luôn bị từ chối tĩnh. Trường struct kiểu struct lồng nhau (`a.b.p`) cũng chưa được native hỗ trợ (`trường 'in' kiểu 'Inner' chưa được hỗ trợ`), nên mục này đóng.
    - Phạm vi con trỏ (cả VM và native): con trỏ tới biến hoặc phần tử mảng khai báo trong khối trong không được gán ra biến khai báo ở khối ngoài (`escape_scope`). Return con trỏ tới bộ nhớ cục bộ, kể cả gián tiếp qua biến `ptr`, bị từ chối. Quy tắc bảo thủ: `&a[i]` và biểu thức phức tạp được coi là trỏ vào phạm vi hiện tại.
    - Test: `tests/ownership/*.veldanava` (`tests/ownership_test.py`, đã nối vào ctest), `tests/native/heap_ownership_ok.veldanava`.
- Con trỏ tới phần tử mảng (`&a[i]`): ĐÃ CÓ ở cả VM và native (VM: `ELEMPTR` mã hóa id mảng + chỉ số; native: địa chỉ thật). Truyền vào hàm `ptr i32`, `*p op= v`, số học `p ± n` đều đã kiểm thử (`tests/native/elem_ptr_*`, `tests/positive/test_elem_ptr_param`).
- Con trỏ native là "mập" 2 từ (địa chỉ + mô tả vùng hợp lệ {lo, hi}): mọi lần đọc/ghi qua con trỏ được kiểm biên và báo lỗi "out of bounds" (kể cả `*(p+5)`, `p-3`, con trỏ heap ra ngoài khối). Mô tả nằm trong khung (mảng cục bộ, `&x`, tham số mảng), trong BSS (mảng toàn cục) hoặc trong header heap (`bare_genesis`, header 32 byte). Con trỏ null (chưa khởi tạo) báo lỗi. Test: `tests/native_errors/runtime_*ptr*`, `tests/native/fat_ptr_mix`.
- Đã làm: hiệu hai con trỏ cùng vùng (native kiểm tra mô tả, VM kiểm tra cùng mảng; khác vùng báo lỗi lúc chạy). Con trỏ toàn cục (chỉ trỏ vào mảng toàn cục). Mảng trả về từ hàm (chỉ mảng toàn cục hoặc lời gọi khác; `establish origin_integer32[] b = f();`).
- Use-after-free qua alias (đọc/ghi con trỏ sau `primordial_release`, kể cả khi khối đã được `bare_genesis` cấp lại): ĐÃ SỬA trên cả ba đích (Linux, baremetal-x64, windows-x64). Header không bao giờ dùng lại; `primordial_release` đánh dấu header lo = 1 nên mọi alias báo "use after free". Kiểm: `tests/native_errors/runtime_uaf_*`, `tests/baremetal_test.py`, `tests/windows_test.py`. Đánh đổi: mỗi lần `bare_genesis` tốn thêm 32 byte header không thu hồi (baremetal: heap 16 MiB; Windows: vùng header 64 MiB cấp sẵn). Thu hồi header cần mục pool bên dưới.
- Native: `traverse` nhận `traverse i belong domain_span(n)` hoặc `domain_span(lo, hi)`. `traverse x belong arr` ĐÃ HỖ TRỢ (C++ và G2, `tests/native/traverse_array_ok`); `domain_span(lo, hi)` ĐÃ HỖ TRỢ (C++ và G2, `tests/native/domain_span_range_ok`; ca lỗi `tests/negative/domain_span_three_args`). `cardinality(f())` và `g(f())` (mảng trả về làm giá trị tạm) ĐÃ HỖ TRỢ: `tests/native/array_call_value_ok`. Con trỏ toàn cục chỉ nhận địa chỉ phần tử mảng toàn cục (không sở hữu).
- Ownership phần tử mảng (`arr[i]`): mượn phần tử (`bond r = &a[i]`) khóa ghi vào mảng gốc (kể cả tham số và mảng toàn cục); gán lại mảng khi đang mượn bị chặn; con trỏ thô `&a[i]` không khóa (thiết kế có sẵn, `escape_scope` vẫn chặn thoát phạm vi). Kiểm: `tests/ownership/index_borrow_*`.
- Trường lớp khi biên dịch native chỉ hỗ trợ `origin_integer32` (xem `docs/KEYWORDS.md` mục 14).
- Pool heap: ĐÃ LÀM trên cả ba đích, cùng một bộ cấp phát: cỡ dữ liệu làm tròn 16 byte; danh sách trống theo thứ tự địa chỉ, first-fit, cắt phần dư (>= 16 byte), gộp khối liền kề khi giải phóng. Vùng: Linux 3 GiB dữ liệu + 1 GiB header; baremetal 16 MiB dữ liệu + 16 MiB header; Windows 256 MiB dữ liệu + 64 MiB header (mỗi vùng một lần, không còn VirtualAlloc/VirtualFree theo từng khối; trước đây mỗi `bare_genesis` là một VirtualAlloc tối thiểu 4 KB). Header không dùng lại (32 byte mỗi lần cấp). Kiểm: `tests/native/heap_pool_grow_ok`, `tests/native/heap_coalesce_ok`, `tests/native/heap_reuse_ok` (cả ba đích). Giới hạn: vùng bump dữ liệu không trả lại cho hệ điều hành (Windows 256 MiB, baremetal 16 MiB, cả phần đã chia mảnh; trước đây Windows không có trần tổng); header không dùng lại nên baremetal tối đa ~524 288 lần cấp (16 MiB header).
- Kiểu f32/f64 khi biên dịch native.
- FFI (`extern`) chỉ trên Linux; Windows báo lỗi biên dịch rõ ràng.

Giới hạn đã biết của VM (không phải của native):
- VM đã phân biệt `i64` (lệnh số học có cờ `wide`, hằng 64 bit qua `IMM64`, codegen theo dõi độ rộng biến). Kết quả khớp native (`tests/native/i64_wide_ops`, `tests/positive/test_i64_wide_ops`). i64 → i32 bị từ chối lúc biên dịch (`tests/negative/i64_to_i32_assign`).
- Rủi ro còn lại của VM: tham chiếu chuỗi và tham chiếu phần tử mảng được mã hóa trong dải `Value`, nên một số i64 đúng bằng vùng này (~9.1e18) bị hiểu nhầm là tham chiếu. Giảm rủi ro bằng cách đặt tham chiếu sát đỉnh i64, không loại bỏ hẳn. Hướng triệt để: tag kiểu riêng cho thanh ghi (việc lớn, chưa làm).
- Độ rộng i64 suy ra tĩnh theo biến, tham số, kết quả hàm, phần tử mảng `array[i64]` và literal (`tests/positive/test_i64_array`). Con trỏ tới i64 chưa được theo dõi độ rộng ở VM.
- Native đã có mảng i64 làm tham số (`tests/native/i64_array_param`) và mảng i64 cục bộ (tối đa 4096 phần tử).
- `deliverance q;` với `establish spatial_link_core_to origin_integer32 q = &x;` (gián tiếp) đã bị chặn ở cả VM và native (`tests/negative/return_elem_indirect`).
- Chuỗi và số dùng chung một thanh ghi 64 bit: tham chiếu chuỗi nằm ngoài dải i32, nên không còn trùng số nguyên (đã sửa `revelation(-2147483648)`).

## Veldanava Hybrid — ĐÃ BỎ

Chế độ Hybrid (`Veldanava/hybrid/`) đã gỡ khỏi repo; lịch sử còn trong git.
