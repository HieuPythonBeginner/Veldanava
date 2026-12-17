# TODO

## Completed

- Parser accepts uppercase `Sanction`.
- Parser accepts flat `Sanction` entries:
  ```veldanava
  Sanction:
      plus;
      myfunc();
      myclass();
  ;
  ```
- Parser rejects sectioned `Sanction` syntax:
  ```veldanava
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
- Lexer keyword mappings were fixed for `and`, `or`, `not`, and `elif`.
- Codegen now supports `and`, `or`, and `not` boolean-style expressions.
- `elif` is fully implemented with codegen, AST, and parser support.
- Legacy tests were migrated to current syntax; full `tests/*.veldanava` suite passes.
- `if (cond):` and `while (cond):` are rejected; use `if cond:` and `while cond:`.
- Docs updated to current syntax.
- Real class/struct backend is implemented for field layout, field access, constructors, and methods.
- Pointer/reference support is implemented across lexer/parser/AST, typechecker, ownership checks, codegen, and VM.

## Remaining

- Migrate legacy tests to current syntax.
  - `Sanction` uppercase only
  - flat sanction entries
  - duplicate sanction rejection
  - sectioned sanction rejection
  - `if` / `while` parentheses rejection
  - current `genesis` prefix rules

## System language foundation gaps

Implement these missing basics before treating Veldanava as a real system language:

1. ~~Real assignment expressions~~ ✅ COMPLETE
   - Assignment parsing implemented in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - AST/codegen support added in `Veldanava/compiler/src/frontend/ast/ast.h` and `Veldanava/compiler/src/backend/codegen/codegen.cpp`.
   - `assignment()` now properly parses `=` and creates `BinaryExprNode` with `BinaryOp::Assign`.

2. ~~Complete `elif` codegen~~ ✅ COMPLETE
   - `elif_chain` is fully implemented in `Veldanava/compiler/src/backend/codegen/codegen.cpp`.
   - Parser already stores `elif_chain` in `Veldanava/compiler/src/frontend/ast/ast.h`.
   - Codegen properly processes elif conditions with condition jumps and body generation.

3. ~~Array and slice support~~ ✅ COMPLETE
   - `ArrayLit` and `IndexExpr` AST nodes added in `Veldanava/compiler/src/frontend/ast/ast.h`.
   - Lexer token support (`LBracket`/`RBracket`) and parser support for array literals and index expressions in `Veldanava/compiler/src/frontend/parser/parser.cpp`.
   - Codegen emits `ARR_NEW`, `ARR_GET`, `ARR_SET`, `ARR_LEN` opcodes in `Veldanava/compiler/src/backend/codegen/codegen.cpp`.
   - VM runtime handles array allocation, get/set, and length in `Veldanava/compiler/src/backend/vm/vm.cpp`.
   - Type syntax `T[]` (e.g. `genesis let i32[] arr = [1, 2, 3];`), index assignment `arr[i] = v`, builtin `len(arr)`.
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

8. Error/result/option model ✅ COMPLETE
    - `Option<T>` (`some`, `none`, `is_some`, `is_none`, `unwrap`, `unwrap_or`) và `Result<T, E>` (`ok`, `err`, `is_ok`, `is_err`, `unwrap_ok`, `unwrap_err`) là enum builtin; giá trị là mảng nội bộ `[tag, value]`.
    - `unwrap` trên None / `unwrap_ok` trên Err là runtime error. `panic` có sẵn.
    - Runtime: `Veldanava/compiler/src/backend/vm/natives.cpp`. Typechecker: `type_enum_builtin`.
    - Test: `tests/positive/test_option_result.veldanava`, `tests/negative/test_option_unwrap_none.veldanava`.
    - Main files: `Veldanava/compiler/src/frontend/ast/ast.h`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/backend/vm/vm.cpp`.

9. Real module system ✅ COMPLETE
    - Replaced minimal `Incorporate` behavior with namespace/export/selective rules.
    - Two forms: `Incorporate IDENT;` (whole) and `Incorporate IDENT only IDENT (, IDENT)*;` (selective).
    - Call sites use `module::name`; typechecker and codegen resolve qualified names and reject symbols not incorporated.
    - Main files: `Veldanava/compiler/src/frontend/module/module_loader.cpp`, `Veldanava/compiler/src/frontend/parser/parser.cpp`, `Veldanava/compiler/src/backend/codegen/codegen.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `modules/`.

10. Correct typechecker
    - Make identifier type inference return variable/type info, not identifier names.
    - Add function signature lookup and real call type checking.
    - Main files: `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.h`, `Veldanava/compiler/src/frontend/ast/ast.h`.

13. Stronger ownership and borrow checking ✅ COMPLETE (phạm vi hiện tại)
    - `ref` giữ borrow chia sẻ theo scope; borrow được giải phóng khi thoát scope.
    - Ghi trực tiếp vào biến đang bị `ref` giữ bị chặn; ghi qua `*p` vào `ref` immutable bị chặn.
    - Pass ownership nay cũng kiểm tra code top-level (trước đây bị bỏ qua).
    - `ptr` là con trỏ thô, không khóa.
    - Added const variable mutation rejection in ownership module.
    - Tests: `tests/negative/test_ref_assign_while_borrowed*.veldanava`, `tests/positive/test_ref_scope_release.veldanava`.
    - Main files: `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

14. Runtime memory model — partially implemented (handle-based)
    - `malloc` trả về handle; `mem_get`/`mem_set`/`mem_len` đọc/ghi theo chỉ số, kiểm tra biên.
    - Khối có trạng thái: double free, use-after-free, handle không hợp lệ đều là runtime error.
    - Khối còn sống khi kết thúc chương trình được cảnh báo `[WARNING] ... leak`.
    - Chưa có: con trỏ tới phần tử heap. Không dùng GC; hướng quản lý bộ nhớ là theo scope/ownership.
    - Tests: `tests/positive/test_heap_mem.veldanava`, `tests/negative/test_heap_*.veldanava`.
    - Memory block management with `add_memory_block`, `free_memory_block`, `get_memory_block`.
    - Main files: `Veldanava/compiler/src/backend/vm/vm.h`, `Veldanava/compiler/src/backend/vm/vm.cpp`, `Veldanava/compiler/src/main.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

15. FFI / `extern` / C ABI — partially implemented (Linux x86-64)
    - `genesis extern func f(a: i32, ...) -> i32;` không có thân; symbol được tra bằng `dlsym`.
    - Giới hạn: tối đa 6 tham số; kiểu `i32`/`i64`/`u32`/`u64`/`bool`; trả về kiểu nguyên hoặc `void`. Windows chưa hỗ trợ.
    - Test: `tests/positive/test_extern_labs.veldanava`, `tests/negative/test_extern_bad_type.veldanava`.
    - Native function registration via `register_function` in VM.
    - Main files: `Veldanava/compiler/src/backend/vm/vm.h`, `Veldanava/compiler/src/backend/vm/vm.cpp`, `Veldanava/compiler/src/main.cpp`, `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`.

16. Const correctness ✅ COMPLETE
    - `const` declarations are enforced against mutation in the typechecker (`mark_mutation`) and ownership modules.
    - Main files: `Veldanava/compiler/src/middle/typechecker/typechecker.cpp`, `Veldanava/compiler/src/middle/ownership/ownership.cpp`.

## Native backend (x86-64 Linux) — đang làm

Đường dịch: `veldanc file.veldanava --native -o out` sinh machine code trực tiếp từ AST (không assembler, không linker ngoài). Mã nằm ở `Veldanava/compiler/src/backend/native/native_codegen.cpp`. Chạy không cần `--native` vẫn là VM như cũ.

Đã có:
- i32, bool, phép toán số học, so sánh, bit, dịch bit, `and`/`or`/`not` (có short-circuit).
- `let`/`genesis let`, gán, gán ghép (`+=`...), `if`/`elif`/`else`, `while`, `break`, `continue`, `return`.
- Hàm người dùng có tham số, đệ quy, gọi chéo (đã kiểm tra độ sâu 100000).
- `print(...)` với số và chuỗi literal (cùng định dạng với VM).
- Con trỏ `ptr i32`: `&x` (biến cục bộ), `*p` đọc/ghi, số học `p + i` / `p - i` (đơn vị là i32).
- Heap địa chỉ thô: `raw_alloc(n)` (mmap) và `raw_free(p)` (munmap). Lỗi: kích thước <= 0, hết bộ nhớ, chia cho 0, free con trỏ không phải khối đang sống (double free).
- Mỗi khối heap có header 16 byte (kích thước, khối kế tiếp) để `raw_free` kiểm tra double free và con trỏ sai.
- `-2147483648` là literal hợp lệ (chỉ ngay sau dấu trừ). `INT_MIN / -1` wrap về `INT_MIN`, không crash.
- Test: `tests/native/*.veldanava` (+ `.expected`), `tests/native_errors/` (lỗi biên dịch và lỗi chạy), `tests/native_test.py` (đã nối vào ctest).

Chưa có (theo thứ tự ưu tiên):
- Quản lý bộ nhớ: KHÔNG dùng GC. Hướng: quản lý theo scope/ownership. Quyết định đã chốt:
    - Gán con trỏ sở hữu sang biến khác (`let ptr i32 q = p;`) là **move**: `p` không dùng lại được (lỗi biên dịch).
    - Hàm trả về con trỏ sở hữu (ví dụ `-> ptr i32` từ `raw_alloc`) thì **chuyển quyền** cho người gọi.
    - Biến sở hữu con trỏ ra khỏi scope mà chưa free thì **lỗi biên dịch** (không tự free ngầm). Người viết phải `raw_free` rõ ràng.
    - Còn cần làm rõ: luồng điều khiển (if/else, while, break, return) khi tính rò rỉ. Đến khi có kiểm tra, `raw_free` thủ công vẫn là cách duy nhất giải phóng.
- Literal `i32` không gán được cho biến `i64` (native chưa có kiểu i64).
- Biến toàn cục (top-level `let`), mảng, `for`, `switch`, class, chuỗi động, import/incorporate.
- Gom nhiều cấp phát vào pool. Hiện mỗi `raw_alloc` là một `mmap` riêng, tối thiểu 4 KB.
- Ownership cho heap: khối tự giải phóng khi ra khỏi scope (thiết kế đang chờ).
- Windows (cần ABI khác), các kiểu i64/u32/f64.
- Tự bootstrap (trình dịch viết bằng Veldanava dịch chính nó).

Lỗi đã biết của VM (không phải của native):
- Giá trị int trùng dải tham chiếu chuỗi (`INT_MIN` đến `INT_MIN + số_chuỗi`): `print(-2147483647 - 1)` in `print`. Cách sửa: mở rộng thanh ghi VM lên 64-bit.
- Hàm đệ quy gọi chéo (`is_even`/`is_odd` trong `tests/native/functions.veldanava`) làm VM không in gì cho `main`. Chưa khoanh vùng xong.

## Veldanava Hybrid — ĐÃ BỎ

Chế độ Hybrid (`Veldanava/hybrid/`) đã gỡ khỏi repo; lịch sử còn trong git.
