# Velzard — Ngôn ngữ mô tả phần cứng (HDL)

> **Trạng thái:** bản thiết kế, chưa triển khai. Velzard hiện vẫn là interpreter C++ cũ.

> Trạng thái: **bản thiết kế đề xuất**, chưa triển khai. Cú pháp trong tài liệu này là minh họa, chưa chốt.

## 1. Hiện trạng

`Velzard/` hiện là interpreter ngôn ngữ đa dụng (có `func`, `class`, `freeze`/`thaw`/`crystal`...). Chưa có khái niệm module, tín hiệu, xung clock hay logic tổ hợp. Đại tu nghĩa là thay mô hình thực thi: từ "chạy lệnh tuần tự" sang "mô tả mạch song song theo clock".

## 2. Nghiên cứu: lấy gì từ các HDL khác

| Nguồn | Điểm mạnh cần giữ | Điểm yếu cần tránh |
|---|---|---|
| **VHDL** | Kiểu mạnh; `std_logic_vector`, `signed`, `unsigned` không trộn lẫn nếu thiếu ép kiểu. Bắt lỗi độ rộng lúc biên dịch. | Dài dòng, nhiều nghi thức. |
| **Verilog** | Ngắn gọn, quen thuộc. | Lỗi ngầm: mở rộng độ rộng âm thầm, `wire` tự sinh, thiếu `else` tạo latch. |
| **SystemVerilog** | Tập con có kiểu (`always_ff`, `always_comb`), struct gói, enum, interface, SVA (assertion), DPI-C. | Nhiều đặc tính, khó học toàn bộ. |
| **Chisel / SpinalHDL** | Generator viết bằng ngôn ngữ đầy đủ, tham số hóa tốt, interface/bundle, FSM và FIFO tích hợp sẵn. Theo nhận xét của người dùng trên Reddit, SpinalHDL dễ dùng hơn Chisel (đây là ý kiến cá nhân, không phải đánh giá chính thức). | Phải có hai tầng công cụ; netlist sinh ra khó đọc. |
| **Clash** (Haskell) | Mô hình stream thuần, kiểm tra kiểu mạnh. Tác giả nói rõ Clash *không* phải high-level synthesis vì vẫn gắn với clock. | Cần kiến thức Haskell. |
| **BSV** (Bluespec) | Rule với guard, lập lịch xung đột tự động. | Mô hình khác hẳn RTL. |

Tham khảo: [FPGA Guide – HDL languages](https://www.fpgaguide.com/topics/hdl-languages/), [TT Lab – HDL 2026](https://ttlab.hopto.org/blog/culture/2026-05-16-hardware-hdl-chip-design-2026-systemverilog-chisel-spinalhdl-amaranth-yosys-verilator-tinytapeout-deep-dive?lang=en), [Clash FAQ](https://clash-lang.readthedocs.io/en/v1.4.3/general/faqs.html), [VLSI Web – DPI](https://vlsiweb.com/direct-programming-interface/), [Reddit r/FPGA – SpinalHDL vs Chisel](https://www.reddit.com/r/FPGA/comments/106jcff/which_you_woukd_choose_between_spinalhdl_chisel/).

**Kết luận thiết kế**: lấy kiểu mạnh và độ rộng tường minh của VHDL, cú pháp gọn của Verilog/SV, khối `comb`/`seq` tách bạch, và generator tham số hóa của Chisel/SpinalHDL. Tránh các bẫy ngầm của Verilog.

## 3. Nguyên tắc ngữ nghĩa cốt lõi

1. **Không mở rộng độ rộng ngầm.** `u8 + u8` vẫn là `u8`, tràn thì bỏ bit cao và phải ghi rõ. Muốn mở rộng thì gọi `widen(x)`.
2. **Không tạo latch ngầm.** Khối `comb` bắt buộc gán mọi đầu ra trên mọi nhánh. Thiếu nhánh là lỗi biên dịch.
3. **Tách rõ tổ hợp và tuần tự.** `comb` không có trạng thái; `seq` chỉ được ghi `reg`.
4. **Kiểm tra miền clock.** Tín hiệu từ miền clock A đọc sang miền B phải qua bộ đồng bộ hoặc FIFO, nếu không thì báo lỗi.
5. **Case phải đầy đủ** (exhaustive) hoặc có `default`.

## 4. Các cấp độ

### Cấp 1 — Basic
- `module`, cổng `in` / `out` / `inout`, khai báo `wire`, `reg`.
- Kiểu: `bit`, `u1..u64`, `s1..s64` (có dấu), `bool`.
- Khối `comb { }` và `seq on clk { }`, reset đồng bộ/bất đồng bộ.
- `if`, `match` (exhaustive), toán tử bit và số học có kiểm tra độ rộng.
- Instance module với port đặt tên.
- Hằng số `const` và tham số độ rộng.

### Cấp 2 — Advanced
- `interface` / bundle với hướng cổng (kiểu SpinalHDL/SV interface), dùng cho bus như AXI-Stream, valid/ready.
- `fsm` là khối bậc nhất: trạng thái, chuyển trạng thái, đầu ra theo trạng thái.
- Miền clock có kiểu (`clock domain`), kiểm tra qua lại miền.
- Primitive: `fifo<T, N>`, `pipeline` (chèn thanh ghi giữa các tầng), bộ đồng bộ hai flop.
- Module tham số hóa (generic) với ràng buộc kiểu.
- `generate for` / `generate if`.
- Struct gói, enum có kiểu.
- Assertion: `assert`, `assume`, `cover` (kiểu SVA đơn giản).

### Cấp 3 — Extreme
- **Elaboration thời biên dịch**: chạy hàm thuần lúc biên dịch để sinh mạch (kiểu Chisel nhưng có kiểm tra kiểu tốt hơn).
- **Mô hình stream**: `Stream<T>` với pipeline và backpressure, viết dạng hàm thuần (lấy ý từ Clash, không làm HLS đầy đủ).
- **Rule và lập lịch** (kiểu BSV): khai báo `rule` có guard, bộ lập lịch phát hiện xung đột ghi cùng thanh ghi.
- **Formal verification**: sinh property cho bounded model checking (ví dụ qua SymbiYosys). Đây là mục tiêu lâu dài, cần công cụ bên ngoài.
- **Mô phỏng nội bộ**: trình mô phỏng sự kiện, xuất VCD để xem sóng.
- **Testbench có cấu trúc**: viết test bằng Velzard hoặc gọi phần mềm qua giao diện kiểu DPI (phần này nối với Veldora).

## 5. Ví dụ minh họa (cú pháp chưa chốt)

```
module counter {
    in  clk: clock;
    in  rst: reset;
    in  en: bit;
    out count: u8;

    reg value: u8 = 0;

    seq on clk, reset rst {
        if en {
            value = value + 1;   // u8 + literal -> u8, tràn tự bỏ bit cao
        }
    }

    comb {
        count = value;
    }
}
```

## 6. Backend

- **Giai đoạn 1**: sinh **SystemVerilog** (tập con có kiểu), để dùng Verilator, Icarus, Yosys và các công cụ sẵn có. Đây là đường đi nhanh nhất để có kết quả thật.
- **Giai đoạn 2**: trình mô phỏng nội bộ của Velzard, phục vụ test nhanh và xuất VCD.
- **Giai đoạn 3**: sinh VHDL (nếu cần), và đường formal.

## 7. Phạm vi và thứ tự làm

1. Cấp 1, sinh SystemVerilog, có bộ test (positive/negative) theo mẫu `tests/` của Veldanava.
2. Cấp 2, interface và FSM.
3. Cấp 3, theo nhu cầu.

## 8. Câu hỏi cần bạn quyết

- Giữ phong cách từ khóa hiện tại (`freeze`, `crystal`...) hay dùng từ khóa kiểu HDL (`module`, `comb`, `seq`)? Đề xuất: dùng từ khóa HDL để dễ học và dễ đối chiếu với tài liệu sẵn có.
- Backend giai đoạn 1 là SystemVerilog (đề xuất) hay mô phỏng nội bộ trước?
- Cú pháp dùng dấu ngoặc nhọn `{ }` (như Velgrynd hiện tại) hay thụt đầu dòng như Veldanava?
