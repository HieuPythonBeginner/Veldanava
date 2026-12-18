# Veldanava Annotation System

> **Lưu ý:** tài liệu chú thích có thể còn cú pháp cũ. Tên từ khóa hiện tại: [KEYWORDS.md](KEYWORDS.md).

## Tổng quan

Veldanava hỗ trợ **2 loại gate ở đầu file** (`#`) và **annotation generic** (`@`). Chỉ compiler built-in mới có effect compile-time/runtime; user tự định nghĩa annotation mới không cần sửa lexer.

---

## 3 Permission Gates

### Gate 1: `#Pre_Descent Primordial_Regalia` — God Mode

Bật mọi quyền nặng (genesis, top-level statement, Sanction, switch, Incorporate, ...). Phải có mặt **trước** `#Beginning_Eden` và `@star_king`.

### Gate 2: `#Beginning_Eden` — Basic Features

Bật `let`, `func`, control flow (`if`/`while`/`for`), print, ... Phải đứng **sau** God Mode.

### Gate 3: `@star_king` — Sovereign (file-level annotation)

Cho phép gọi `Initialize_Heaven` runtime statement. Phải đứng **sau** 2 gates trên.

---

## Dependency Chain

```
#Pre_Descent Primordial_Regalia     (Gate 1: God Mode)
    ↓ unlocks annotation tồn tại
  @star_king                        (Gate 3: Sovereign)
    ↓ unlocks statement
  Initialize_Heaven                 ← cần thêm #Beginning_Eden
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
| `Initialize_Heaven;` (statement) | `@star_king` + `#Beginning_Eden` | `Permission denied: 'Initialize_Heaven' requires @star_king` HOẶC `requires #Beginning_Eden` |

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

### 1. Minimum file — chỉ cần print, không dùng annotation

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden
Sanction: print(); ;

func main():
    print(42);
;
```

### 2. `@star_king` — mở quyền gọi `Initialize_Heaven`

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden
@star_king
Sanction: print(); ;

func main():
    print(1);
    print(2);
    Initialize_Heaven;
;
```

### 3. `@dragonoid` — biến sống sót qua reset

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden
@star_king
Sanction: print(); plus; minus; ;

func main():
    @dragonoid let i32 lives = 3;
    let i32 score = 0;

    print(lives);     // 3
    print(score);     // 0

    lives = 2;
    score = 100;

    print(lives);     // 2
    print(score);     // 100

    Initialize_Heaven;   // reset: lives giữ = 2, score wipe = 0
;
```

### 4. Annotation custom — không có effect

```veldanava
#Pre_Descent Primordial_Regalia
#Beginning_Eden
@my_custom_annotation
@another_one
Sanction: print(); ;

func main():
    print(1);
;
```

`@my_custom_annotation` và `@another_one` được lexer scan thành `Annotation` token, parser silently ignore. Không throw, không warning.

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

### CodeGen (`backend/codegen/codegen.cpp`)

Chỉ emit opcode cho built-in:
- `@dragonoid` → emit `MARK_DRAGONOID` sau `let`
- `Initialize_Heaven` → emit `INIT_HEAVEN`

Annotation khác → ignored tại codegen, không emit gì.

### VM (`backend/vm/vm.cpp`)

- `INIT_HEAVEN` → wipe tất cả registers NGOẠI TRỪ dragonoid slots, wipe arrays/objects, halt
- `MARK_DRAGONOID` → lưu register vào `dragonoid_reg_to_value_`

---

## Negative Tests (11 cases)

| Test | Scenario | Expected |
|------|----------|----------|
| `test_star_king_no_god_mode.veldanava` | Dùng `@star_king` không có `#Pre_Descent Primordial_Regalia` | throw |
| `test_initialize_heaven_no_sovereign.veldanava` | Gọi `Initialize_Heaven` không có `@star_king` | throw |
| `test_initialize_heaven_no_eden.veldanava` | Gọi `Initialize_Heaven` thiếu `#Beginning_Eden` | throw |
| `test_dragonoid_no_eden.veldanava` | Dùng `@dragonoid` thiếu `#Beginning_Eden` | throw |
| 7 negative khác | Various permission/parse errors | throw |

---

## Thêm built-in annotation mới

Để thêm `@pure` (function no side-effect) chẳng hạn:

1. **Lexer**: không cần sửa (đã generic)
2. **Parser**: thêm `if (ann == "@pure") { ... }` ở nơi xử lý function annotation
3. **AST**: thêm field `is_pure` vào `FuncDeclNode`
4. **CodeGen**: emit thông tin vào bytecode nếu cần
5. **VM**: skip side-effect tracking nếu pure

User có thể dùng `@pure` ngay. Không cần đăng ký trước.
