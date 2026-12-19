# Veldanava: bảng đổi tên từ khóa

Tài liệu này ghi lại việc đổi tên từ khóa và hàm dựng sẵn của Veldanava.
Đổi cứng: từ cũ không còn dùng được, không có từ đồng nghĩa (alias).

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

## Bảng đổi: import

| Từ cũ | Từ mới |
|---|---|
| `Incorporate` | `Incorporate` (giữ nguyên, là cú pháp import duy nhất) |

Đã bỏ:

- `import` (từ khóa riêng, trùng nghĩa với `Incorporate`).
- `as` (alias của `import`). Không có alias.
- Lệnh `import x { ... }` dạng chọn lọc: dùng `Incorporate x sanctioned_only a, b;` (từ `only` cũ).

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

| Từ cũ | Từ mới | Ý nghĩa |
|---|---|---|
| `plus` | `unification` | cộng |
| `minus` | `separation` | trừ |
| `multi` | `amplification` | nhân |
| `div` | `fragmentation` | chia |
| `mod` | `modulusesidue` | chia lấy dư (`%`) |
| `bit_and` | `metatron_and` | AND bit |
| `bit_or` | `uriel_or` | OR bit |
| `bit_xor` | `sariel_xor` | XOR bit |
| `shl` | `celestial_shift` | dịch trái |
| `shr` | `inverse_shift` | dịch phải |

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

## Từ khóa mới: cấp phép khai báo trong `Sanction:`

| Từ khóa | Dùng để |
|---|---|
| `Sanc_invoke <tên>;` | Cấp phép hàm do người dùng viết (và phương thức) |
| `Sanc_genus <tên>;` | Cấp phép class (`genus`) |
| `Sanc_composaggregate <tên>;` | Cấp phép struct (`composaggregate`) |

## Không đổi

- `genesis`, `Genesis`, `Sanction`, `Primordial_Regalia`, `Initialize_Heaven`
- `#Pre_Descent`, `#Beginning_Eden`
- `@dragonoid`, `@star_king`
- `Incorporate`
- Tên module thư viện: `io`, `math`, `string` (ví dụ `Incorporate string;`, `string::str_len(...)`, file `modules/string.veldanava`)
- Tên nội bộ không phải từ khóa người dùng: `band`, `bor`, `bxor`, `array`, `heap`

## Ghi chú

1. **`none` và `void` đổi chéo, có chủ đích.**
   - `none` thành `void` (hàm dựng sẵn).
   - `void` (kiểu) thành `nihility`.

2. **`mod` là phép chia lấy dư** (`%`), là toán tử thật trong VM và native. Tên `modulusesidue` giữ như đã đề xuất.

3. **Thông báo lỗi dùng tên kiểu mới.** Ví dụ `ngoài phạm vi origin_integer32`. Các câu tiếng Việt khác giữ nguyên.

4. **Chưa đổi:** `docs/` (ngoài file này), `TODO.md`, `README.md`. Các file này vẫn ghi cú pháp cũ.
