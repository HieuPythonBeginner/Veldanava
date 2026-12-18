# Veldanava: bảng đổi tên từ khóa

Tài liệu này ghi lại việc đổi tên từ khóa và tên hàm dựng sẵn của Veldanava.
Đọc theo thứ tự: bảng đổi, phần không đổi, rồi ghi chú cần xem lại.

## Đổi gì

Mỗi từ cũ được thay bằng một từ mới trong:

- Bảng từ khóa của lexer (`frontend/lexer/keyword_table.h`).
- Danh sách từ được phép trong khối `genesis:` (`frontend/parser/permission_lists.h`).
- Chuỗi trong trình biên dịch, VM, native, typechecker, ownership.
- Chuỗi trong extension VS Code (`extensions/veldanava-syntax`).
- Mọi file `.veldanava` trong repo (tests, modules, showcase).

Chỉ đổi từ khóa ở chỗ là cú pháp. Chuỗi ký tự trong chương trình và comment giữ nguyên.

## Bảng đổi: điều khiển và khai báo

| Từ cũ | Từ mới |
|---|---|
| `if` | `verdict` |
| `else` | `otherwise` |
| `elif` | `nextlaw` |
| `while` | `endure` |
| `for` | `traverse` |
| `in` | `belong` |
| `switch` | `fate` |
| `case` | `fatebound` |
| `default` | `baseline` |
| `match` | `recognition` |
| `break` | `absolute_severance` |
| `continue` | `cycle_shift` |
| `return` | `deliverance` |
| `let` | `establish` |
| `const` | `immutable` |
| `var` | `vessel_of_creation` |
| `func` | `invoke` |
| `extern` | `foreign` |
| `class` | `genus` |
| `struct` | `composaggregate` |
| `ptr` | `spatial_link_core_to` |
| `ref` | `bond` |
| `namespace` | `realm` |
| `export` | `proclaim` |
| `import` | `incorporate` |
| `as` | `under` |
| `only` | `sanctioned_only` |

## Bảng đổi: kiểu và literal

| Từ cũ | Từ mới |
|---|---|
| `i32` | `origin_integer32` |
| `i64` | `origin_integer64` |
| `u32` | `origin_unsigned32` |
| `u64` | `origin_unsigned64` |
| `f32` | `astral_float32` |
| `f64` | `astral_float64` |
| `bool` | `judgment` |
| `string` | `inscription` |
| `char` | `rune` |
| `void` | `nihility` |
| `true` | `veracious` |
| `false` | `fallacious` |
| `Option<T>` | `uncertainty<T>` |
| `Result<T, E>` | `causality<T, E>` |

## Bảng đổi: toán tử logic

| Từ cũ | Từ mới |
|---|---|
| `and` | `conjunction` |
| `or` | `alternity` |
| `not` | `antithesis` |

## Bảng đổi: toán tử khai trong `Sanction:`

| Từ cũ | Từ mới |
|---|---|
| `plus` | `unification` |
| `minus` | `separation` |
| `multi` | `amplification` |
| `div` | `fragmentation` |
| `mod` | `modulusesidue` |
| `bit_and` | `metatron_and` |
| `bit_or` | `uriel_or` |
| `bit_xor` | `sariel_xor` |
| `shl` | `celestial_shift` |
| `shr` | `inverse_shift` |

## Bảng đổi: hàm dựng sẵn

| Từ cũ | Từ mới |
|---|---|
| `print` | `revelation` |
| `scribe` | `akashic_record` |
| `range` | `domain_span` |
| `len` | `cardinality` |
| `panic` | `cataclysm_of_fatality` |
| `strcat` | `rune_fusion` |
| `malloc` | `genesis_memory` |
| `free` | `manifest` |
| `raw_alloc` | `bare_genesis` |
| `raw_free` | `primordial_release` |
| `mem_get` | `akashic_read` |
| `mem_set` | `akashic_write` |
| `mem_len` | `spatial_measure` |
| `some` | `existent` |
| `none` | `void` |
| `is_some` | `has_essence` |
| `is_none` | `is_void` |
| `ok` | `fulfilled` |
| `err` | `breached` |
| `is_ok` | `is_sanctioned` |
| `is_err` | `is_breached` |
| `unwrap` | `unseal` |
| `unwrap_or` | `fallback_extract` |
| `unwrap_ok` | `unseal_virtue` |
| `unwrap_err` | `unseal_error` |

## Không đổi

Các mục sau giữ nguyên theo yêu cầu:

- `genesis`, `Genesis`, `Sanction`, `Primordial_Regalia`, `Initialize_Heaven`
- `#Pre_Descent`, `#Beginning_Eden`
- `@dragonoid`, `@star_king`
- `Incorporate` (xem ghi chú 1)
- Tên module thư viện: `io`, `math`, `string`
- Tên nội bộ không phải từ khóa người dùng: `band`, `bor`, `bxor`, `array`, `heap`

## Ghi chú cần xem lại

1. **`import` và `Incorporate` là hai cú pháp khác nhau.**
   - `incorporate x;` (từ `import`) có alias `under` và import chọn lọc.
   - `Incorporate x;` nạp module.
   - Hai chữ chỉ khác chữ hoa và thường. Có thể nên đổi một trong hai.

2. **`none` và `void` đổi chéo.**
   - `none` thành `void` (hàm).
   - `void` (kiểu) thành `nihility`.
   - Sau khi đổi, `void` chỉ còn là tên hàm dựng sẵn, không còn là kiểu.

3. **`mod` thành `modulusesidue`** được giữ đúng như bản đề xuất. Có thể là gõ nhầm (ví dụ `modulus_residue`). Nếu muốn sửa, cần đổi lại trong mã, tests và extension, rồi chạy lại toàn bộ suite.

4. **`string` vẫn là tên module thư viện.**
   - Lệnh: `incorporate string;`
   - Lời gọi: `string::str_len(...)`
   - File: `modules/string.veldanava`, dòng `realm string:`
   - Chỉ kiểu `string` (trong tham số, biến) đổi thành `inscription`.

5. **Thông báo lỗi dùng tên kiểu mới.**
   - Ví dụ: `ngoài phạm vi origin_integer32`.
   - Các câu tiếng Việt khác trong thông báo giữ nguyên.

6. **Chưa đổi.**
   - Tài liệu trong `docs/` (ngoài file này), `TODO.md`, `README.md`.
   - Ngôn ngữ Velzard, Velgrynd, Veldora (không thuộc phạm vi).
