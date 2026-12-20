# Đa nền tảng cho backend native: freestanding, bare-metal, Windows

Trạng thái: bước A1 và A2 xong. A1: mọi lệnh `syscall` đi qua `sys_insn()`. A2: số hiệu gom vào enum `Sys` và hàm `sys_nr()` (18 chỗ gọi). ELF Linux không đổi: 112 ca giống hệt baseline từng byte, 64 ca lỗi giống mã thoát, `bootstrap.sh` đạt điểm cố định. Bộ tự host (`selfhost/native/`) chưa đổi, nên chưa có đường cho hệ điều hành khác. Các bước B, C chưa làm.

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
