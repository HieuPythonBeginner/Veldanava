# Đa nền tảng cho backend native: freestanding, bare-metal, Windows

Trạng thái: bước A1, A2, B0 và B1 xong. B0: `veldanc --native --target <hệ>` với `linux-x64` (mặc định), `baremetal-x64` và `windows-x64`; `windows-x64` vẫn báo `[NATIVE ERROR] ... chưa được hỗ trợ` và không tạo file. B1: `baremetal-x64` đã sinh ELF chạy được (xem mục "Kết quả B1"). ELF Linux không đổi (112 ca giống baseline từng byte). PE là bước C.

## Hiện trạng (đo trên mã nguồn)

- `Veldanava/compiler/src/backend/native/native_codegen.cpp` sinh ELF x86-64 tĩnh, một segment
  `PT_LOAD`, không libc, không `PT_INTERP`. Chương trình đã "freestanding" theo nghĩa không
  dùng thư viện C, nhưng vẫn gọi kernel Linux trực tiếp.
- Các lệnh `syscall` nằm ở khoảng 18 vị trí. Số hiệu đang dùng: 0 (read), 1 (write),
  2 (open), 3 (close), 8 (lseek), 9 (mmap), 11 (munmap), 32, 60 (exit), và một số lệnh gán
  `mov eax, N` còn cần xác minh ngữ cảnh.
- Hàm sinh sẵn (`emit_print_int`, `emit_raw_alloc`, `emit_raw_free`, `emit_die`,
  `emit_str_concat`, `emit_int_to_str`, `emit_str_index`, ...) đều dùng syscall trực tiếp.
- Builtin đụng hệ điều hành: `revelation` (in), `receive_line` (đọc stdin),
  `read_archive` / `inscribe_archive` / `inscribe_heap` / `inscribe_bytes` (file),
  `bare_genesis` / `primordial_release` / `genesis_memory` (heap qua mmap).
- `native/include/vel/native/x64_elf.h` chỉ có ghi ELF Linux.
- Windows: `TODO.md` ghi "Windows chưa hỗ trợ" cho native; không có bộ ghi PE.

## Mục tiêu

1. **Lớp OS trừu tượng cho backend.** Mọi lệnh gọi hệ điều hành đi qua một giao diện:
   `os_write(fd, buf, len)`, `os_read(fd, buf, len)`, `os_open`, `os_close`,
   `os_alloc(n)`, `os_free(p, n)`, `os_exit(code)`. Mỗi target cài đặt giao diện này.
   Điều kiện: đầu ra ELF Linux hiện tại không đổi từng byte (đối chiếu bằng `errcmp`
   và `check_gen`, cùng bộ `bootstrap.sh`).
2. **Target Linux freestanding** (đã có một phần). Giữ nguyên, chỉ đưa vào lớp OS.
3. **Target bare-metal.** Không syscall. Console qua cổng serial (I/O port hoặc MMIO),
   heap là vùng tĩnh do linker cấp, thoát bằng vòng lặp `hlt`. Builtin file
   (`read_archive`, `inscribe_*`) báo lỗi khi biên dịch cho target này, không sinh mã sai.
   Cần: điểm vào `_start` tùy chỉnh, linker script, cờ `--target=baremetal`.
4. **Target Windows x64 (PE32+).** Cần bộ ghi PE: DOS header, PE header, section table,
   import table (kernel32: `GetStdHandle`, `WriteFile`, `ReadFile`, `CreateFileA`,
   `CloseHandle`, `VirtualAlloc`, `VirtualFree`, `ExitProcess`). Tuân theo ABI Windows x64:
   tham số rcx, rdx, r8, r9, shadow space 32 byte, stack căn 16. Gọi qua IAT.
   Cross-compile từ Linux chỉ cần bộ ghi PE (không cần máy Windows). Chạy native trên
   Windows cần thêm kiểm chứng trên máy Windows thật.

## Kết quả B1 (bare-metal)

Thiết kế đã triển khai trong `native_codegen.cpp` (nhánh `Target::BareMetalX64`; nhánh Linux giữ nguyên byte):

- **Console:** `write` và `read` qua cổng serial COM1 (0x3F8 dữ liệu, 0x3FD trạng thái). Routine
  `emit_bare_io` giữ quy ước thanh ghi của syscall (rsi, rdx, rdi được khôi phục; rcx, r11, rax
  bị ghi như syscall Linux). `read` dừng ở `\n`, ở Ctrl-D (EOF như tty) hoặc khi đủ số byte yêu cầu.
- **Thoát:** `exit` nhảy tới `cli; hlt` (lặp). Không có mã thoát để trả về; mã thoát không quan sát được.
- **Heap:** bump allocator trong BSS (4 MiB), cộng danh sách khối trống first-fit. `raw_free` đưa khối
  vào danh sách trống thay cho `munmap`. Kiểm tra double free vẫn hoạt động (danh sách khối sống).
- **Stack:** 64 KiB trong BSS, `rsp` đặt ở đầu `_start`.
- **Builtin cần hệ điều hành:** `revelation<->read_archive`, `revelation<->inscribe_archive`,
  `revelation<->inscribe_bytes`, `revelation<->inscribe_heap`, `invocation_count`,
  `invocation_arguments` báo `[NATIVE ERROR] ... cần hệ điều hành` lúc biên dịch.

Kiểm chứng (`tests/baremetal_test.py`, chạy bằng Python có `unicorn`; không có thì bỏ qua):

- 24 ca `tests/native` có `.expected` chạy trong Unicorn, stdout khớp từng byte (kể cả `read_line` với `.stdin`).
- 3 ca dùng builtin file/argv bị từ chối lúc biên dịch.
- Đối chiếu thêm (không nằm trong bộ repo): 94 ca khớp đầu ra với bản Linux, 13 ca lỗi lúc chạy khớp thông báo lỗi Linux,
  64 ca lỗi lúc biên dịch trùng với Linux.
- 112 ELF Linux vẫn giống baseline từng byte; `bootstrap.sh` vẫn BOOTSTRAP OK.

Giới hạn đã biết (ghi nhận, không sửa trong B1):

- Không có MMU, nên không có bẫy truy cập bộ nhớ đã giải phóng. `test_heap_use_after_free`
  trên Linux bị SIGSEGV (do `munmap`); trên bare-metal chương trình đọc giá trị cũ (0) và thoát bình thường.
  Đây là khác biệt có chủ đích cho đến khi có kiểm tra vùng sống.
- Không có EOF thật trên cổng serial: đọc hết dữ liệu nhập thì người dùng phải gõ Ctrl-D.
- Selfhost (`selfhost/native/`) chưa có cờ `--target`. Chỉ backend C++ hỗ trợ bare-metal.

## Thứ tự và cổng kiểm chứng

| Bước | Nội dung | Cổng kiểm chứng |
|---|---|---|
| A | Lớp OS trừu tượng, Linux giữ nguyên | `errcmp` 176/176, `check_gen` 25/25, ELF Linux không đổi từng byte |
| B | Bare-metal: console, heap tĩnh, `_start`, linker script | Ca tối thiểu chạy trên QEMU (nếu có) hoặc kiểm tra cấu trúc ELF; builtin file báo lỗi rõ ràng |
| C | Bộ ghi PE + import kernel32, cross-compile | Ca `hello` sinh `.exe`; kiểm định dạng bằng công cụ đọc PE; chạy trên Windows thật nếu có |
| D | Song song với A–C: ghi test cho từng target | Bộ test riêng cho target, không làm đổi bộ Linux |

## Rủi ro

- Phá đầu ra Linux khi tách lớp OS. Giảm rủi ro bằng cổng byte-identical ở bước A.
- Windows x64 ABI khác Linux ở số thanh ghi tham số và shadow space; mọi chỗ gọi hàm
  người dùng và builtin phải kiểm lại.
- Bare-metal không có file: một số chương trình hợp lệ trên Linux sẽ không biên dịch được
  cho bare-metal. Đây là hành vi đúng, cần báo lỗi thay vì sinh mã sai.
- Bộ tự biên dịch (`selfhost/native/`) cũng sinh mã syscall. Mọi đổi thay ở backend C++
  phải được port lại vào Veldanava, nếu không `bootstrap.sh` sẽ lệch.
