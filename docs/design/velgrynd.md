# Velgrynd — Ngôn ngữ đồ họa / shader (GPU)

> **Trạng thái:** bản thiết kế, chưa triển khai. Velgrynd hiện vẫn là JIT C++ cũ.

> Trạng thái: **bản thiết kế đề xuất**, chưa triển khai. Cú pháp trong tài liệu này là minh họa, chưa chốt.

## 1. Hiện trạng

`Velgrynd/` hiện là demo JIT: parser nhận từ khóa `ignite`, `overdrive`, `scorch`, `burst`, `blaze`, nhưng chưa sinh mã GPU thật. Đại tu nghĩa là chuyển sang ngôn ngữ shader thật, biên dịch ra SPIR-V (Vulkan) và các đích khác.

## 2. Nghiên cứu: các ngôn ngữ shader hiện nay

| Ngôn ngữ | Điểm mạnh | Điểm yếu |
|---|---|---|
| **GLSL** (Khronos) | Chuẩn của OpenGL và Vulkan, công cụ Khronos chính thống. | Không có template, mở rộng tính năng bằng extension. |
| **HLSL** (Microsoft) | Template, overloading, shader model rõ ràng, dùng được trên Direct3D và Vulkan qua SPIR-V. | Gắn nhiều với hệ Microsoft. |
| **WGSL** (WebGPU) | An toàn: kiểm tra *uniformity* cho đạo hàm, atomic là kiểu riêng. | Ít tính năng nâng cao, thiếu generic. |
| **MSL** (Metal) | Gần C++, có template, `simdgroup_matrix`. | Chỉ dành cho Apple. |
| **Slang** (NVIDIA, mở) | Mô-đun, generic và interface, **tự động vi phân (autodiff)**, sinh mã cho D3D12, Vulkan, Metal, WebGPU, CUDA. Đã dùng trong Falcor. | Cú pháp gần HLSL, cần biên dịch. |
| **Halide** | Tách **thuật toán** (làm gì) khỏi **lịch trình** (làm thế nào: tile, vectorize, song song). | Chỉ cho xử lý ảnh/mảng. |
| **Taichi** | Tách cấu trúc dữ liệu (ví dụ lưới thưa) khỏi tính toán; có autodiff. | Chuyên mô phỏng vật lý. |

Tham khảo: [Sparkles – So sánh shading languages](https://sparkles-docs.pages.dev/research/shading-languages/comparison), [Recursive AI – HLSL vs GLSL 2026](https://recursiveai.org/oneshader/articles/hlsl-vs-glsl/), [Slang](https://github.com/shader-slang/slang), [Slang blog – 2024](https://shader-slang.org/blog/2024/11/20/theres-a-lot-going-on-with-slang/), [Halide autoscheduler (CMU)](http://graphics.cs.cmu.edu/projects/renderergenerator/), [Guided optimization for Halide](https://arxiv.org/html/2107.12567.pdf), [Taichi/Teg – UCSD](https://cseweb.ucsd.edu/~tzli/Differentiable_Visual_Computing_Challenges_and_Opportunities.pdf).

**Nhận xét quan trọng**: các ngôn ngữ đang hội tụ về cùng một tập tính năng cốt lõi (stage, kiểu vector/ma trận, buffer, barrier, đạo hàm) và cùng một hướng là generic lập trình. Slang là ngôn ngữ đã gộp được nhiều ý này nhất.

## 3. Chọn lọc: lấy gì, bỏ gì

| Tính năng | Lấy từ | Lý do |
|---|---|---|
| Cú pháp C-like, quen thuộc | HLSL / Slang | Dễ đọc, dễ chuyển code cũ. |
| Stage tường minh (`vertex`, `fragment`, `compute`, `mesh`, `task`) | GLSL / SPIR-V | Mỗi stage có đầu vào và đầu ra riêng. |
| Generic và interface | Slang / HLSL | Tránh copy code cho từng kiểu. |
| Module, biên dịch tách rời | Slang | Chia code lớn thành nhiều phần. |
| Atomic là kiểu riêng `Atomic<T>` | WGSL / Slang | Đa nền tảng: MSL và WGSL chỉ cho atomic trên kiểu atomic. |
| Kiểm tra uniformity cho đạo hàm và barrier | WGSL | Bắt lỗi "đạo hàm trong nhánh không đồng nhất" lúc biên dịch. |
| Subgroup / wave operation | GLSL / HLSL | Dùng cho giảm tổng, bầu chọn, trao đổi giữa các lane. |
| Bộ nhớ shared và barrier trong workgroup | Vulkan | Chia sẻ dữ liệu trong nhóm luồng. |
| Tách thuật toán và lịch trình (`schedule`) | Halide | Dành cho pipeline xử lý ảnh, tối ưu mà không đổi kết quả. |
| `@differentiable` (autodiff) | Slang | Khác biệt so với đa số shader language; dùng cho học máy và tối ưu. |
| Đích biên dịch đa nền tảng | Slang | SPIR-V, WGSL, MSL, HLSL từ một nguồn. |

Không lấy: macro kiểu C (`#define` phức tạp), chuỗi chèn kiểu "string pasting" (gây khó bảo trì, Slang đã chỉ ra vấn đề này), và các extension riêng cho từng vendor.

## 4. Các cấp độ (đề xuất)

### Cấp 1 — Shader cơ bản
- Stage `vertex`, `fragment`, `compute`.
- Kiểu: `f16`, `f32`, `i32`, `u32`, `bool`, `vec2/3/4`, `mat2/3/4`.
- Biến đầu vào/đầu ra có semantic (vị trí, built-in).
- Buffer và texture có binding tường minh (`@binding(n)`).
- Hàm, `if`, `for`, `while`, `return`.

### Cấp 2 — Compute và nâng cao
- `workgroup` size, `shared` memory, `barrier()`.
- Subgroup operation (`subgroupAdd`, `subgroupBallot`...).
- Generic và interface cho kiểu và thuật toán.
- Module và liên kết (link) giữa các file.
- `Atomic<T>`.

### Cấp 3 — Chuyên sâu
- `mesh` và `task` shader, ray tracing.
- `@differentiable` và đạo hàm tự động (có tuỳ chỉnh đạo hàm khi cần).
- Khối `schedule` kiểu Halide cho pipeline ảnh, tách khỏi thuật toán.
- Biên dịch đa đích: SPIR-V (chính), WGSL, MSL, HLSL.

## 5. Ví dụ minh họa (cú pháp chưa chốt)

```
shader Blur {
    @binding(0) texture input: Texture2D<vec4>;
    @binding(1) storage output: RWTexture2D<vec4>;

    @compute(workgroup = 8x8)
    fn main(id: GlobalId) {
        let c = input.load(id.xy);
        output.store(id.xy, c);
    }
}

// Tách thuật toán khỏi lịch trình (kiểu Halide)
pipeline blur3(img: Image<f32>) -> Image<f32> {
    algorithm {
        bx(x, y) = (img(x-1, y) + img(x, y) + img(x+1, y)) / 3.0;
    }
    schedule bx {
        tile(x, y, 32, 8);
        vectorize(x, 8);
        parallel(y);
    }
}
```

## 6. Backend

- **Giai đoạn 1**: sinh **SPIR-V** (Vulkan), đích chuẩn của Khronos. Khi viết SPIR-V cần khai báo cấu trúc luồng điều khiển tường minh (merge block cho `if` và vòng lặp).
- **Giai đoạn 2**: WGSL, rồi MSL và HLSL.
- **Giai đoạn 3**: CPU reference interpreter để test mà không cần GPU.

## 7. Phạm vi và thứ tự làm

1. Cấp 1, sinh SPIR-V, có test chạy được bằng CPU reference hoặc Vulkan.
2. Cấp 2, compute, subgroup, module.
3. Cấp 3, theo nhu cầu, bắt đầu từ autodiff hoặc schedule.

## 8. Câu hỏi cần bạn quyết

- Velgrynd dùng cho **đồ họa** (vertex/fragment) hay **tính toán GPU** (compute, học máy) là chính? Ảnh hưởng đến việc ưu tiên stage hay autodiff.
- Đích chính là **SPIR-V/Vulkan** (đề xuất) hay WGSL cho web?
- Có giữ khối `schedule` kiểu Halide không, hay để sau?
