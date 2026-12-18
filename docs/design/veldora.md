# Veldora — Ngôn ngữ liên kết và điều phối (host / glue)

> **Trạng thái:** Veldora đang đóng băng tạm thời (không build mặc định).

> Trạng thái: **đóng băng tạm thời**. Không build mặc định (`-DVEL_BUILD_VELDORA=ON` để bật), không phát triển thêm cho tới khi có quyết định mới. Veldanava không còn chuyển file sang Veldora.
>
> Bản thiết kế đề xuất, chưa triển khai. Cú pháp trong tài liệu này là minh họa, chưa chốt.

## 1. Hiện trạng

`Veldora/` hiện là ngôn ngữ kiểu tiếng Anh (`let x equals 10`, `say x`, `if x less_than y then ... end`). Parser và interpreter còn sơ khai. Dấu `;` kết thúc câu lệnh; `and`/`or` có độ ưu tiên thấp hơn so sánh. `tests/test_veldora_lang.veldora` và `tests/veldora/ops.veldora` đều chạy đúng, kiểm tra bởi `tests/veldora_test.py` (đã nối vào ctest). Hàm `func` do người dùng định nghĩa được biên dịch thật: có tham số, đệ quy, gọi lồng nhau, gọi hàm định nghĩa sau; biến cục bộ tách khỏi biến top-level. Giới hạn hiện tại: hàm không đọc được biến top-level (đọc ra 0); số biến của mỗi phạm vi tối đa 48. Số nguyên và tham chiếu chuỗi dùng hai dải khác nhau (`vm::kStringRefBase`), nên `say 1000` in đúng `1000`. `bridge.cpp` nối tới VM của Veldanava qua `Veldanava/compiler/public/bridge.h`; header public chỉ chuyển tiếp tới định nghĩa trong `src/`, không còn bản sao.

## 2. Vai trò: phần Velzard và Velgrynd không có

Velzard mô tả **mạch** (HDL). Velgrynd mô tả **kernel** chạy trên GPU. Cả hai đều không tự làm được những việc sau, và đó là phần việc của Veldora:

1. **Điều phối (host orchestration)**: chương trình CPU nạp dữ liệu, gọi kernel Velgrynd, chạy mô phỏng Velzard và so kết quả.
2. **Liên kết đa ngôn ngữ (linking)**: nối module Velzard, kernel Velgrynd và thư viện Veldanava trong một ứng dụng, với kiểm tra giao diện lúc biên dịch.
3. **Đồng mô phỏng (co-simulation)**: phần mềm và phần cứng chạy cùng lúc, trao đổi tín hiệu qua một giao diện định nghĩa rõ.
4. **Đồ thị phụ thuộc tác vụ (task DAG)**: tự suy ra thứ tự chạy từ phụ thuộc dữ liệu, không để người viết tự đồng bộ.
5. **Thống nhất bố cục dữ liệu (layout contract)**: một struct khai báo một lần, dùng được ở host, Velzard (`bit[N]`) và Velgrynd (buffer), không lệch byte.

## 3. Nghiên cứu: các mô hình tham khảo

| Mô hình | Ý tưởng lấy | Ghi chú |
|---|---|---|
| **SYCL / oneAPI** | Single source: host và device nằm chung một file; queue, buffer, dependency rõ ràng. | Nền tảng C++; cùng file, nhưng vẫn là hai miền thực thi. |
| **OpenMP target / OpenACC** | Annotation để chuyển việc sang device, runtime tự quản lý đồng bộ. | Phù hợp khi muốn port code tuần tự dần dần. |
| **Task-based data-flow** (TASYCL / TACUDA, 2026) | Kernel và tác vụ host là node trong một DAG, đồng bộ từ phụ thuộc dữ liệu. Nghiên cứu nêu rõ CUDA stream không dùng trực tiếp được trong SYCL queue. | Cho thấy vấn đề tương tác giữa các API là có thật. |
| **Mojo** | Một ngôn ngữ cho nhiều phần cứng, biên dịch qua MLIR. | Mô hình đích: một nguồn, nhiều phần cứng. |
| **DPI-C** (SystemVerilog) | Khai báo `import "DPI-C"` / `export "DPI-C"` ở hai phía, kiểu được ánh xạ tường minh (`int`, `longint`, `bit[N]`...). | Mẫu chuẩn cho gọi qua lại giữa HDL và C. |
| **VPI / VHPI** | Callback đăng ký qua C API, không đổi nguồn HDL. | Phù hợp khi không muốn sửa mã mạch. |

Tham khảo: [TASYCL/TACUDA – arXiv 2602.21897](https://arxiv.org/html/2602.21897), [oneAPI Programming Model](https://www.intel.com/content/www/us/en/docs/oneapi/programming-guide/2024-1/oneapi-programming-model.html), [Mojo – tổng quan](https://explainx.ai/blog/modular-open-sources-mojo-heterogeneous-ai-hardware-august-2026), [VLSI Web – DPI](https://vlsiweb.com/direct-programming-interface/), [Co-simulation – OSVB](https://umarcor.github.io/osvb/intro/cosim.html).

## 4. Các cấp độ (đề xuất)

### Cấp 1 — Điều phối cơ bản
- Biến, hàm, vòng lặp, điều kiện (giữ phong cách tiếng Anh nếu muốn, hoặc chuyển sang cú pháp gần Veldanava).
- Gọi hàm C/C++ qua FFI, nối với `bridge.h` của Veldanava.
- Chạy một module Velzard và một kernel Velgrynd theo thứ tự tuần tự.

### Cấp 2 — Liên kết và đồng mô phỏng
- Khai báo `link` cho module Velzard, kernel Velgrynd, thư viện Veldanava, có kiểm tra giao diện lúc biên dịch.
- Buffer dùng chung host ↔ device, có kiểm tra độ dài và kiểu.
- Co-simulation: host gọi `tick` của mạch Velzard và đọc/ghi cổng, theo kiểu DPI.

### Cấp 3 — Điều phối nâng cao
- Task DAG: tác vụ và kernel là node, phụ thuộc suy ra từ dữ liệu.
- Layout contract: struct dùng chung, sinh kiểm tra bố cục cho cả ba phía.
- Gói module và manifest (khai báo phụ thuộc, phiên bản).

## 5. Ví dụ minh họa (cú pháp chưa chốt)

```
link velzard "counter.vzd" as ctr;
link velgrynd "blur.vgd" as blur;

host main() {
    let frame = load_image("input.png");

    // Kernel GPU và mô phỏng mạch chạy như hai node trong DAG
    let out = blur.dispatch(groups = (64, 64, 1), input = frame);

    ctr.reset();
    ctr.tick(cycles = 1000);
    let n = ctr.read("count");

    say n;
}
```

## 6. Ranh giới với Velzard và Velgrynd

- Veldora **không** mô tả logic phần cứng và **không** viết shader. Nếu cần, phải gọi qua `link`.
- Veldora **không** trùng lexer/parser của Velzard hay Velgrynd. Mỗi ngôn ngữ giữ parser riêng, Veldora chỉ đọc khai báo giao diện (interface) của chúng.

## 7. Phạm vi và thứ tự làm

1. Sửa parser để file test hiện tại chạy được, làm nền cho cấp 1.
2. Cấp 1 và cấp 2 (FFI, link, co-sim cơ bản).
3. Cấp 3 (DAG, layout contract, manifest).

## 8. Câu hỏi cần bạn quyết

- Veldora giữ cú pháp tiếng Anh (`say`, `equals`) hay đổi sang cú pháp gần Veldanava để thống nhất ba ngôn ngữ?
- Veldora là ngôn ngữ **host** (viết chương trình chính, đề xuất) hay chỉ là **ngôn ngữ cấu hình liên kết** (manifest)?
- Có cần chạy trên Windows/macOS không? Việc này ảnh hưởng đến cách gọi FFI và cách dựng binary.
