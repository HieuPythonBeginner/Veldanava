# Đa nền tảng cho backend native: freestanding, bare-metal, Windows

Trạng thái: bước A1, A2, B0, B1, C1, C2 và C3 xong, cộng với tách section W^X của PE. `veldanc --native --target <hệ>` nhận `linux-x64` (mặc định), `baremetal-x64` (B1) và `windows-x64` (C1: PE32+ x64, import kernel32; C2: file I/O qua CreateFileA/ReadFile/WriteFile/SetFilePointerEx/CloseHandle; C3: đối số dòng lệnh qua GetCommandLineA; W^X: .idata RW, .text RX, .bss RW). ELF Linux không đổi (112 ca giống baseline từng byte). Kiểm chứng Windows chỉ bằng mô phỏng và kiểm định cấu trúc PE; chưa chạy trên Windows thật (xem mục "Kết quả C1").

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

## Kết quả C1 (Windows x64, cross-compile)

Triển khai trong `Veldanava/native/include/vel/native/x64_pe.h` (bộ ghi PE) và nhánh `Target::WindowsX64` của `native_codegen.cpp`:

- **Định dạng:** PE32+ (AMD64), console subsystem, không ASLR (không có bảng reloc), entry là `_start`.
  Một section `.veld` RWX gồm: bảng import (IDT, ILT, IAT, tên hàm), code, rồi BSS (vùng ảo, loader điền 0).
- **Import:** chỉ `kernel32.dll`: `GetStdHandle`, `WriteFile`, `ReadFile`, `ExitProcess`, `VirtualAlloc`, `VirtualFree`.
  Mọi lệnh gọi là `call qword [rip+IAT]`; bộ ghi vá disp32 theo vị trí IAT.
- **ABI:** mỗi routine (`win_write`, `win_read`, `win_exit`, `win_mmap`, `win_munmap`) nhận đối số theo quy ước
  syscall Linux (rdi, rsi, rdx), tự căn stack 16 byte, cấp shadow space 32 byte, và khôi phục rdi, rsi, rdx, r8, r9, r10.
  Code người dùng không đổi; chỉ năm điểm OS đổi.
- **Console:** `write` tới STD_OUTPUT (fd 1) hoặc STD_ERROR (fd 2); `read` từ STD_INPUT. Ctrl-Z/EOF: `ReadFile` trả 0 byte.
  `read_line` bỏ `\r` của CRLF (chỉ đích Windows, để khớp chế độ text).
- **Heap:** `VirtualAlloc(MEM_RESERVE|MEM_COMMIT, PAGE_READWRITE)` cho mỗi khối, `VirtualFree(MEM_RELEASE)` khi giải phóng,
  giữ cùng kích thước làm tròn trang như Linux. Dùng bộ nhớ thật: truy cập sau giải phóng gây lỗi bộ nhớ (như Linux).
- **Builtin đối số dòng lệnh** (`invocation_count`, `invocation_arguments`): báo `[NATIVE ERROR] ... chưa được hỗ trợ trên windows-x64` lúc biên dịch.

Kiểm chứng (`tests/windows_test.py`, cần `unicorn`; không có thì bỏ qua):

- Mô phỏng PE trong Unicorn: IAT trỏ tới stub Python theo ABI Windows x64, `ExitProcess` cho mã thoát.
- 24 ca `tests/native` có `.expected`: stdout khớp từng byte, mã thoát 0.
- 8 ca lỗi lúc chạy: thông báo khớp, mã thoát 1. Một ca `read_line` với đầu vào CRLF cho cùng kết quả.
- 3 ca dùng builtin file/argv bị từ chối lúc biên dịch.
- Đối chiếu thêm (ngoài repo, 176 ca): 108 ca khớp cả đầu ra và mã thoát với Linux; 64 ca lỗi biên dịch trùng với Linux;
  1 ca use-after-free thoát bằng lỗi truy cập bộ nhớ (Linux: SIGSEGV); 3 ca file/argv bị từ chối như trên.
- `pefile` đọc đúng: machine, entry point, PE32+, subsystem, bảng import kernel32.
- 112 ELF Linux giống baseline từng byte; `bootstrap.sh` vẫn BOOTSTRAP OK; `baremetal_test.py` 27/27.

Giới hạn đã biết (ghi nhận):

- Chưa chạy trên Windows thật. Cần máy Windows để xác nhận `hello.exe` và chương trình native khác chạy đúng.
- Section RWX: `pefile` cảnh báo "Both IMAGE_SCN_MEM_WRITE and IMAGE_SCN_MEM_EXECUTE". Đã xử lý ở mục "Kết quả W^X".
- Không có đối số dòng lệnh trên Windows (2 builtin `invocation_*`; cần đọc `GetCommandLineA` và tách tham số).
- Không ký số, không manifest, không tài nguyên; không có bảng exception (không cần vì không có C++ EH).

## Kết quả C2 (file I/O trên Windows)

Triển khai trong nhánh `Target::WindowsX64` của `native_codegen.cpp`. Code người dùng và đường dẫn Linux không đổi.

- **open:** `win_open` gọi `CreateFileA`. Quyền: O_RDONLY, O_WRONLY, O_RDWR ánh xạ sang GENERIC_READ/WRITE.
  Tạo và cắt: O_CREAT|O_TRUNC -> CREATE_ALWAYS, O_CREAT -> OPEN_ALWAYS, O_TRUNC -> TRUNCATE_EXISTING, còn lại -> OPEN_EXISTING.
  Lỗi trả -1 (INVALID_HANDLE_VALUE), cùng dấu âm như Linux. Chia sẻ đọc và ghi.
- **read/write:** fd 0 là STD_INPUT; fd 1, 2 là STD_OUTPUT, STD_ERROR; giá trị khác là HANDLE tệp
  (HANDLE của Windows không bao giờ bằng 0, 1 hay 2).
- **lseek:** `SetFilePointerEx`; SEEK_SET/CUR/END trùng giá trị với FILE_BEGIN/CURRENT/END.
- **close:** `CloseHandle`. Kết quả bị bỏ qua như Linux.
- Builtin `read_archive`, `inscribe_archive`, `inscribe_bytes`, `inscribe_heap` chạy được; bare-metal vẫn từ chối.

Kiểm chứng:

- `tests/windows_test.py` (36 ca): thêm `test_io_stdlib` và `heap_inscribe` (ghi rồi đọc lại tệp thật trong thư mục tạm).
  Emulator mở tệp thật bằng disposition của Windows.
- Đối chiếu với Linux trên 176 ca: 110 ca khớp cả đầu ra và mã thoát; 64 ca lỗi biên dịch trùng; 1 ca use-after-free thoát bằng
  lỗi bộ nhớ (Linux: SIGSEGV); 1 ca argv bị từ chối.
- Ca lỗi file: đọc tệp không có trả 0; ghi vào thư mục không có trả 0; ghi rồi đọc lại đúng nội dung. Kết quả khớp Linux.
- 112 ELF Linux giống baseline từng byte; `bootstrap.sh` BOOTSTRAP OK; `baremetal_test.py` 27/27.

## Kết quả C3 (đối số dòng lệnh trên Windows)

Triển khai trong `emit_win_argv()` của `native_codegen.cpp`. Đường Linux không đổi.

- `invocation_count` và `invocation_arguments` trên windows-x64 gọi `GetCommandLineA` (lần gọi đầu) rồi tách
  chuỗi dòng lệnh thành khối kiểu argv Linux: `[argc][argv[0]]...[argv[n-1]][NULL]`, các chuỗi nằm phía sau.
  Ô entry trỏ tới khối, nên hai builtin này dùng y hệt đường Linux (`argc-1`, bỏ tên chương trình).
- Tách theo khoảng trắng (space, tab). Dấu nháy kép bao quanh đối số có khoảng trắng và không vào chuỗi kết quả;
  `""` là một đối số rỗng, như Linux. Cờ BSS `argv_flag_` đảm bảo chỉ tách một lần.
- Giới hạn: không xử lý escape bằng dấu gạch chéo ngược như CRT của Windows; đối số chứa nháy kép hoặc gạch chéo ngược chưa được kiểm.
- Bare-metal vẫn từ chối `invocation_count` và `invocation_arguments` lúc biên dịch.

Kiểm chứng:

- `tests/windows_test.py` (36 ca): `test_argv_bytes` chuyển từ danh sách "từ chối" sang ca chạy được; harness
  dựng dòng lệnh từ `.args` và so `.expected`, `.exitcode` (3).
- Đối chiếu với Linux trên 176 ca: 111 ca khớp cả đầu ra và mã thoát; 64 ca lỗi biên dịch trùng; 1 ca use-after-free
  (Linux: SIGSEGV, Windows: lỗi đọc bộ nhớ). Không còn ca argv bị từ chối.
- 112 ELF Linux giống baseline từng byte; `bootstrap.sh` BOOTSTRAP OK (khớp 25, lỗi 0; `ok 176 bad 0`);
  `baremetal_test.py` 27/27.

## Kết quả W^X (PE tách section)

Thay section `.veld` RWX bằng ba section, không section nào vừa ghi được vừa thực thi được:

- `.idata` (RW, RVA 0x1000): IDT, ILT, IAT, tên hàm, tên DLL. IAT phải ghi được vì loader điền địa chỉ hàm.
- `.text` (RX): code, bắt đầu tại bội của 0x1000.
- `.bss` (RW, kích thước ảo): biến toàn cục, loader điền 0.

BSS phải nằm ngay sau code vì codegen tính sẵn độ lệch rip-relative tới biến toàn cục. Vì vậy Asm đệm code
tới bội 0x1000 khi sinh Windows (`finish(kPeCodePad)`); Linux và bare-metal giữ `pad = 1`. Bộ ghi PE từ chối
code không đệm đúng, và cắt phần đuôi toàn 0 khỏi file (loader điền 0 cho phần còn lại của VirtualSize).

Kiểm chứng:

- `tests/windows_test.py` (36/36): mô phỏng map mỗi section với quyền riêng (`.text` không ghi được, `.bss` và `.idata` không chạy được).
  `check_pe_structure` từ chối mọi section vừa ghi vừa chạy. Kiểm âm: ghi vào trang RX cho `UC_ERR_WRITE_PROT`.
- `pefile` đọc đúng ba section với đặc tính trên, không cảnh báo RWX.
- Đối chiếu với Linux trên 176 ca: 111 khớp, 64 cùng từ chối, 1 use-after-free như C2/C3 (không đổi).
- 112 ELF Linux giống baseline từng byte; `bootstrap.sh` BOOTSTRAP OK; `baremetal_test.py` 27/27.

## Ghi chú ngôn ngữ: phạm vi truy cập, `#Beginning_Eden`, `->+<-`

Không thuộc nền tảng nhưng đổi cú pháp chung, nên ghi ở đây để đối chiếu với bộ tự biên dịch.

- Phạm vi truy cập bắt buộc: `Genesis_Imperium` (private), `Celestial_Innheritance` (protected), `Omniversal_Providence` (public). Áp dụng cho `invoke`, `genus`, `composaggregate`, `proclaim` và thành viên trong class/struct. Thiếu phạm vi là lỗi cú pháp, không có mặc định. `proclaim` giữ nguyên, không thay thế.
- Kiểm truy cập (cả C++ và bộ tự biên dịch): `private` thành viên chỉ dùng được trong class sở hữu; `protected` dùng được trong class sở hữu hoặc cùng realm. Hàm, genus và composaggregate cấp cao nhất không bị kiểm phạm vi (người dùng chọn).
- `#Beginning_Eden` là bắt buộc: thiếu thì không dùng được gì (Sanction, genesis, toán tử, từ khóa). Cổng này có ở cả C++ và bộ tự biên dịch.
- `sanction ->+<- genesis <khai báo>` (tiền tố `sanction` viết thường; trước đây là `Sanction ->+<- genesis`, nay dạng hoa bị từ chối): khai báo được cấp phép ngầm (không cần `Sanc_invoke`/`Sanc_genus`/`Sanc_composaggregate`) và vẫn phải có phạm vi truy cập. Cầu nối phủ cả dòng header (ví dụ `verdict x <-`), không chỉ khai báo kế tiếp; không cấp phép các khai báo còn lại trong khối thân. Ở thân khối (câu lệnh trong hàm, `verdict`/`endure`/`traverse`/`fate`…) `sanction ->+<- genesis <từ khóa câu lệnh>` cấp phép đúng câu lệnh kế tiếp thay cho tiền tố `genesis`; không lan vào khối lồng bên trong (`tests/negative/keyword_license_nested`).
- Cầu nối `->+<-` là toán tử nối `sanction` (cấp phép) với `genesis` (từ khóa). Hai bên độc lập; cái nào chưa khai báo thì cầu nối khai báo ngầm cái đó. Phạm vi là dòng chứa `->+<-`: toán tử (`+ - * /`…) cùng dòng được cấp phép ngầm (`tests/positive/bridge_ops_ok`); dòng thân khối không được cấp phép (`tests/negative/bridge_body_op`). Viết `sanction` và `genesis` liền nhau mà không có `->+<-` thì báo `[POWER CONFLICT] xung đột quyền năng tại dòng N` (`tests/negative/power_conflict_fused`). Bộ tự biên dịch dùng bảng dòng token `TLB` (ngay sau vùng typechecker) và cờ `NIB` của nút; `TC_END` tăng lên `TLB + TMAX`.
- Ba từ khóa nhóm trong khối `Sanction:` (cấp phép cả nhóm):
  - `Primordial_Actuation;`: mọi toán tử (cộng, trừ, nhân, chia, so sánh…).
  - `Ontological_Dominion;`: mọi phạm vi (`Genesis_Imperium`, `Celestial_Innheritance`, `Omniversal_Providence`).
  - `Existential_Archetype;`: mọi kiểu nguyên thủy (`origin_integer32`, `judgment`, `inscription`, `nihility`…). Có thể cấp phép từng kiểu, ví dụ `origin_integer32;`.
- Chuỗi từ khóa: `sanction ->+<- genesis verdict ...` cấp ngầm cả chuỗi từ khóa khác cùng dòng với `->+<-` (C++ `keyword_prefix_missing`, selfhost `prefix_missing`). Chỉ cùng dòng, không lan sang dòng khác: `tests/negative/bridge_chain_no_leak`.
- Kiểu nguyên thủy là mặc định cấm: dùng kiểu mà `Sanction:` không cấp phép thì báo `SANCTION ERROR kiểu '…' chưa được cấp phép`. Kiểm này không có ngoại lệ `->+<-`.
- Cấp phép phạm vi (mặc định cấm): phạm vi dùng ở đâu cũng phải được một khối `Sanction:` cấp phép bằng dòng `Genesis_Imperium;`, `Celestial_Innheritance;` hoặc `Omniversal_Providence;`. Thiếu thì SANCTION ERROR `phạm vi '…' chưa được cấp phép`. Ngoại lệ: phạm vi trên dòng `->+<-` (cầu nối). Cấp phép có hiệu lực toàn tệp, kể cả khối `Sanction:` lồng trong thân hàm; khai báo lặp lại không bị lỗi. Module cũng được kiểm (C++ `check_visibility_licenses`; bộ tự biên dịch `vis_license_ok`).

Bộ tự biên dịch (`selfhost/`) đã port đủ:

- Parser: bảng phụ `NVB` (phạm vi) và `NIB` (cờ ->+<-) theo chỉ số nút, xóa khi tạo nút. Không dùng ô của nút: slot 3/4 dùng cho nhiều loại nút, slot 10/11 chứa kiểu. Token `->+<-` là `TK_InlineSanction` (101).
- Typechecker: phạm vi của hàm nằm ở slot 6 của bản ghi FNB (chưa dùng); phạm vi trường nằm trong bảng `FVB` mới, ngay sau vùng cũ. `TC_END` tăng lên 15085080. Lớp đang kiểm là `tc_cur_cls`, đặt khi kiểm thân genus.
- Lỗi phát hiện khi port: nhánh field trong thân class (`establish`/`immutable` có phạm vi) không ghi phạm vi, nên bị bỏ qua kiểm tra. Đã sửa.

Kiểm chứng:

- `test_runner` 142/142 sau `fdd444a` (C++ `veldanc`; `native_test` 44/0; `ownership_test` 13/0; `windows_test` 36; `baremetal_test` 27). Trước đó 138/138 khi chốt giai đoạn cấp phép (mới: `keyword_license_stmt_ok`, `keyword_license_nested`; `keyword_groups_ok`, `type_individual_ok`, `type_unlicensed`, `sanction_capital_inline`, `ops_not_granted`; trước đó:  `visibility_tour`, `visibility_access_ok`, `visibility_license_ok`; từ chối: `vis_missing_on_func`, `vis_missing_on_genus`, `vis_missing_on_member`, `inline_sanction_no_vis`, `no_beginning_eden`, `private_field_outside_class`, `private_method_outside_class`, `vis_unlicensed_func`, `vis_inline_next_only`).
- `windows_test` 36/36, `baremetal_test` 27/27, `native_test` 44/44, `ownership_test` 13/13.
- So ELF Linux với baseline `9346c32` trên 176 ca cũ: 112 giống từng byte, rc không đổi. Phần codegen không đổi trong vòng cấp phép này.
- `bootstrap.sh`: G1 == G2 == G3; `check_gen` 25/25.
- `errcmp` (C++ và G2, 193 ca): 193/193 khớp về mã thoát và ELF.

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
