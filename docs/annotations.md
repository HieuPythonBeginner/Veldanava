# Veldanava Annotation System

> **Lưu ý:** tài liệu chú thích có thể còn cú pháp cũ. Tên từ khóa hiện tại: [KEYWORDS.md](KEYWORDS.md).

## Tổng quan

Veldanava hỗ trợ **2 loại gate ở đầu file** (`#`) và **annotation generic** (`@`). Chỉ compiler built-in mới có effect compile-time/runtime; user tự định nghĩa annotation mới không cần sửa lexer.

---

## 3 Permission Gates

### Gate 1: `#Pre_Descent Primordial_Regalia` — God Mode

Bật mọi quyền nặng (khai báo từ khóa không cần liệt kê trong `Genesis:`, top-level statement, Sanction, switch, Incorporate, ...). Phải có mặt **trước** `#Beginning_Eden` và `@star_king`.

### Gate 2: `#Beginning_Eden` — Basic Features

Bật các từ khóa cấu trúc và kiểm soát luồng (`establish`, `invoke`, `verdict`, `endure`, `traverse`, ...) khi được khai báo trong `Genesis:`. Phải đứng **sau** God Mode.

### Gate 3: `@star_king` — Sovereign (file-level annotation)

Cho phép gọi `Initialize_Heaven`. Phải đứng **sau** 2 gates trên. Ngoài ra `Initialize_Heaven` cần `Initialize_Heaven;` trong `Sanction:` (không trong `Genesis:`) và ít nhất một biến `@dragonoid` được khai báo trước đó.

---

## Dependency Chain

```
#Pre_Descent Primordial_Regalia     (Gate 1: God Mode)
    ↓ unlocks annotation tồn tại
  @star_king                        (Gate 3: Sovereign)
    ↓ unlocks statement
  Initialize_Heaven                 ← cần thêm #Beginning_Eden, @dragonoid đã khai báo, Initialize_Heaven; trong Sanction
    ↓ requires
  #Beginning_Eden                   (Gate 2: Basic Features)
    ↓ unlocks annotation
  @dragonoid                        (var-level annotation)
```

### Quy luật chi tiết

| Syntax | Yêu cầu | Throw nếu thiếu |
|--------|---------|-----------------|
| `@star_king` (file-level) | `#Pre_Descent Primordial_Regalia` | `Permission denied: '@star_king' requires god mode` |
| `@dragonoid` (var-level) | `#Beginning_Eden` | `Permission denied: '@dragonoid' requires #Beginning_Eden` |
| `Initialize_Heaven;` (statement) | `@star_king` + `#Beginning_Eden` + `@dragonoid` đã khai báo + `Initialize_Heaven;` trong `Sanction:` (không trong `Genesis:`) | `'Initialize_Heaven' cần chế độ tối cao` / `cần '#Beginning_Eden'` / `cần ít nhất một biến '@dragonoid'` / `chưa được cấp phép` |

---

## Lore Mapping

| Concept | Vai trò |
|---------|---------|
| **Primordial Regalia** | Quyền năng nguyên thủy, tối cao. Có nó mới có nền tảng để dùng `@star_king`. |
| **Star King** | Annotation đánh dấu module được phép "sống sót" qua reset. User vẫn phải viết tay để chỉ định. |
| **Beginning Eden** | Thế giới có thời gian, có state, có biến. Tất cả annotation runtime phụ thuộc nó. |
| **Dragonoid** | Sinh vật runtime sống sót qua thảm họa. Sản phẩm của Eden. |
| **Initialize_Heaven** | Hành động "khởi tạo lại thiên đường". Reset runtime, halt, giữ dragonoid values. |

---

## Code mẫu

Các ví dụ dưới đây đã biên dịch và chạy đúng với `veldanc` hiện tại.

### 1. Tệp tối thiểu — chỉ cần khai báo quyền, không dùng annotation

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    deliverance;
;

Sanction:
    Existential_Archetype;
    Omniversal_Providence;
    revelation();
    establish;
;

Omniversal_Providence invoke main() -> origin_integer32:
    revelation(42);
    deliverance 0;
;
```

Đầu ra: `42`.

### 2. `@star_king` — mở quyền gọi `Initialize_Heaven`

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

@star_king
Genesis:
    invoke;
    establish;
    deliverance;
;

Sanction:
    Existential_Archetype;
    Omniversal_Providence;
    revelation();
    establish;
;

Omniversal_Providence invoke main() -> origin_integer32:
    revelation(1);
    revelation(2);
    deliverance 0;
;
```

Đầu ra: `1`, `2`.

### 3. `@dragonoid` — biến sống sót qua reset

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

@star_king
Genesis:
    invoke;
    establish;
    deliverance;
;

Sanction:
    Existential_Archetype;
    Omniversal_Providence;
    revelation();
    establish;
    Initialize_Heaven;
;

Omniversal_Providence invoke main() -> origin_integer32:
    @dragonoid establish origin_integer32 lives = 3;
    establish origin_integer32 score = 0;
    revelation(lives);
    revelation(score);
    lives = 2;
    score = 100;
    revelation(lives);
    revelation(score);
    Initialize_Heaven;
    deliverance 0;
;
```

Đầu ra: `3`, `0`, `2`, `100`, rồi `Initialize_Heaven` reset runtime nhưng giữ `dragonoid` (`lives` vẫn là 2, `score` không được giữ).

### 4. Annotation custom — không có effect

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden

Genesis:
    invoke;
    establish;
    deliverance;
;

Sanction:
    Existential_Archetype;
    Omniversal_Providence;
    revelation();
    establish;
;

Omniversal_Providence invoke main() -> origin_integer32:
    @my_custom_annotation
    establish origin_integer32 x = 1;
    revelation(x);
    deliverance 0;
;
```

`@my_custom_annotation` được lexer scan thành token `Annotation` và parser bỏ qua. Không báo lỗi, không cảnh báo. Đầu ra: `1`.

---

## Generic Mechanism

### Lexer (`frontend/lexer/lexer.cpp`)

```cpp
// scan_annotation()
if (peek() == '@' && isalpha(peek_next())) {
    advance();  // consume '@'
    while (isalnum(peek()) || peek() == '_') advance();
    return make_token(TokenType::Annotation);  // 1 token duy nhất
}
```

Bất kỳ `@xxx` nào cũng thành `Annotation` token, lexeme = `"@xxx"`. Không cần khai báo trước.

### Parser (`frontend/parser/parser.cpp`)

```cpp
if (match(lexer::TokenType::Annotation)) {
    std::string ann = prev().lexeme;  // "@xxx"
    program->file_annotations.push_back(ann);
    if (ann == "@star_king") {
        if (!has_god_mode_) throw ...;
        is_sovereign_ = true;
    }
    // unknown annotation: silently ignore
    continue;
}
```

### CodeGen (`backend/native/native_codegen.cpp`)

Chỉ sinh mã cho built-in:
- `@dragonoid` → đánh dấu biến sau `establish`
- `Initialize_Heaven` → sinh mã in thông báo reset rồi dừng

Annotation khác → bỏ qua tại codegen, không sinh mã.

### Native (`backend/native/native_codegen.cpp`)

- `Initialize_Heaven` → in `[Initialize_Heaven] Runtime reset complete (dragonoid values preserved)` rồi dừng
- `@dragonoid` → giá trị được ghi nhận lúc dừng

---

## Negative tests

Danh sách đầy đủ nằm trong `tests/negative/` (mỗi ca có `.errmsg`). Các ca liên quan đến annotation:

| Test | Scenario | Expected |
|------|----------|----------|
| `test_star_king_no_god_mode.veldanava` | Dùng `@star_king` không có `#Pre_Descent Primordial_Regalia` | throw |
| `test_initialize_heaven_no_sovereign.veldanava` | Gọi `Initialize_Heaven` không có `@star_king` | throw |
| `test_initialize_heaven_no_sanction.veldanava` | Gọi `Initialize_Heaven` không có `Initialize_Heaven;` trong `Sanction:` | throw |
| `test_initialize_heaven_no_dragonoid.veldanava` | Gọi `Initialize_Heaven` khi chưa khai báo `@dragonoid` | throw |
| `test_initialize_heaven_in_genesis.veldanava` | Khai báo `Initialize_Heaven` trong `Genesis:` | throw |
| `builtin_no_sanction.veldanava` | Gọi `revelation(...)` không có trong `Sanction:` | throw |
| `builtin_qualified_no_sanction.veldanava` | Gọi `chain<->rune_fusion(...)` không có trong `Sanction:` | throw |
| `test_initialize_heaven_no_eden.veldanava` | Gọi `Initialize_Heaven` thiếu `#Beginning_Eden` | throw |
| `test_dragonoid_no_eden.veldanava` | Dùng `@dragonoid` thiếu `#Beginning_Eden` | throw |

---

## Thêm built-in annotation mới

Để thêm `@pure` (function no side-effect) chẳng hạn:

1. **Lexer**: không cần sửa (đã generic)
2. **Parser**: thêm `if (ann == "@pure") { ... }` ở nơi xử lý function annotation
3. **AST**: thêm field `is_pure` vào `FuncDeclNode`
4. **CodeGen**: emit thông tin vào bytecode nếu cần
5. **Backend**: bỏ qua theo dõi tác dụng phụ nếu pure

User có thể dùng `@pure` ngay. Không cần đăng ký trước.
