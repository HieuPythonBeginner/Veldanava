#pragma once
// Giải mã nội dung ký tự '...' thành mã Unicode (kiểu rune).
// Dùng chung cho VM và native để hai đường cho cùng giá trị.
//
// Nhận vào chuỗi thô giữa hai dấu nháy (lexer không xử lý escape):
//   - escape: \n \t \r \0 \\ \' \" ; escape khác: lấy ký tự sau dấu \.
//   - ký tự UTF-8 nhiều byte: giải mã thành một mã Unicode.
//   - chuỗi rỗng: 0 (giữ hành vi cũ).
// Byte không hợp lệ trong UTF-8: lấy giá trị byte đó.

#include <cstdint>
#include <string>

inline std::int64_t decode_char_literal(const std::string& raw) {
    if (raw.empty()) return 0;
    auto byte = [&](std::size_t i) { return static_cast<unsigned char>(raw[i]); };
    if (raw[0] == '\\') {
        if (raw.size() < 2) return '\\';
        switch (raw[1]) {
            case 'n': return 10;
            case 't': return 9;
            case 'r': return 13;
            case '0': return 0;
            default: return byte(1);  // \\ \' \" và các escape khác
        }
    }
    unsigned char c0 = byte(0);
    if (c0 < 0x80 || raw.size() == 1) return c0;
    int extra = 0;
    std::int64_t cp = 0;
    if ((c0 & 0xE0) == 0xC0) { extra = 1; cp = c0 & 0x1F; }
    else if ((c0 & 0xF0) == 0xE0) { extra = 2; cp = c0 & 0x0F; }
    else if ((c0 & 0xF8) == 0xF0) { extra = 3; cp = c0 & 0x07; }
    else return c0;
    if (raw.size() < static_cast<std::size_t>(extra) + 1) return c0;
    for (int i = 1; i <= extra; ++i) {
        unsigned char ci = byte(static_cast<std::size_t>(i));
        if ((ci & 0xC0) != 0x80) return c0;
        cp = (cp << 6) | (ci & 0x3F);
    }
    return cp;
}
