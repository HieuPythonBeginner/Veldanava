# Veldanava Language Support

Syntax highlighting for the Veldanava programming language in Visual Studio Code.

---

## The Star King Dragon's Gift

Named after **Veldanava** (ヴェルダナーヴァ), the Star King Dragon and Creator God of the Tensura universe who shaped reality itself through ultimate divine power. This extension brings the cosmic elegance of the True Dragon's language to your code editor.

> *"The being who created the Central World and countless other worlds, giving up omnipotence to become part of his own creation."*

---

## Features

- Syntax highlighting for `.veldanava` files
- Support for keywords: `Genesis`, `Sanction`, `Incorporate`, `Primordial_Regalia`, `Beginning_Eden`, `invoke`, `genus`, `composaggregate`, `establish`, `immutable`, `vessel_of_creation`, `verdict`, `otherwise`, `nextlaw`, `endure`, `traverse`, `deliverance`
- Support for type keywords: `origin_integer32`, `origin_integer64`, `origin_unsigned32`, `origin_unsigned64`, `astral_float32`, `astral_float64`, `judgment`, `inscription`, `rune`, `nihility`
- String literals, f-strings, integers and floats
- Comment toggling with `//`

---

## Màu theo cấp (lore Veldanava)

Từ khóa được chia bốn cấp, theo ba trạng thái của Veldanava trong lore (Post-Descent, Pre-Descent, True Form) và trạng thái Nihility:

| Cấp | Màu | Từ khóa tiêu biểu |
|---|---|---|
| **safe** (Post-Descent) | xanh dương | `verdict`, `endure`, `establish`, `invoke`, kiểu `origin_integer32`... |
| **danger** (Pre-Descent) | đỏ ↔ vàng luân phiên | `Sanction`, `Sanc_invoke`, `Incorporate`, `bond`, `realm` |
| **god** (True Form) | 7 màu chảy + phát sáng nhịp | `#Pre_Descent`, `Primordial_Regalia`, `#Beginning_Eden`, `Genesis`, `@star_king` |
| **nihility** (Nihility Collapse) | tím ↔ lavender, phát sáng | `nihility`, `absolute_severance` |

Có hai lớp màu:

- **Màu tĩnh** (luôn có): theme *Veldanava Starfield* và TextMate grammar. VS Code không cho màu chuyển động trong grammar hay semantic tokens, nên đây là lớp nền.
- **Màu động** (tùy chọn, mặc định bật): mỗi từ khóa god được tô từng ký tự với bảng 7 màu, màu chảy theo thời gian, và phát sáng theo nhịp. Được vẽ bằng `TextEditorDecorationType`.

Cài đặt:

- `veldanava.dynamicColors.enabled` — bật/tắt màu động (mặc định `true`).
- `veldanava.dynamicColors.fps` — số khung hình mỗi giây, 2–30 (mặc định `12`). Giảm nếu máy chậm.
- Lệnh **Veldanava: Bật/tắt màu động**.

Mở `samples/tiers.veldanava` để xem đủ bốn cấp. Bảng phân cấp nằm trong `src/tiers.ts`; grammar được kiểm tra khớp với bảng đó bởi `npm test`.

**Lưu ý:** việc phân cấp là thiết kế của extension (dựa trên lore), không phải quy tắc của trình biên dịch. Muốn đổi cấp của một từ, sửa `TIER_WORDS` trong `src/tiers.ts` và nhóm `keyword.tier.*` trong `syntaxes/veldanava.tmLanguage.json`, rồi chạy `npm test`.

## Parser

Parser trong `server/parser.ts` đọc cú pháp hiện tại của Veldanava (khối thụt lề kết thúc bằng `;`, `establish Type name = …;`, `Genesis:` và `Sanction:`). Nó chịu lỗi (không bao giờ treo) và báo lỗi cú pháp trực tiếp trong VS Code, gồm cả thiếu header `#Pre_Descent`, thiếu `;` cuối nhánh `verdict`, và tiền tố `genesis` đã bỏ. Đã kiểm với tất cả ví dụ trong `tests/positive` và mã nguồn selfhost của dự án.

## Kiểm thử

```
npm install
npm test
```

Chạy parser trên tests và selfhost, đối chiếu bảng từ khóa với `keyword_table.h` của trình biên dịch, kiểm tra grammar khớp bảng cấp, và kiểm tra bộ tính màu động.

## Installation (Local)

1. Download and install the extension manually:
   - Zip the `veldanava-syntax` folder
   - In VS Code: `Extensions` → `...` → `Install from VSIX`

---

## Publishing to VS Code Marketplace

```bash
npm install -g @vscode/vsce
vsce package
vsce publish
```

Requires a Personal Access Token from https://marketplace.visualstudio.com/manage.