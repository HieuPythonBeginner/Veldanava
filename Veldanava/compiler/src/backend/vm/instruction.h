#pragma once
#include <cstddef>
#include <limits>

namespace vm {


enum class Opcode {
    NOP, MOV, ADD, SUB, MUL, DIV, MOD,
    BITAND, BITOR, BITXOR, BITNOT,
    SHL, SHR,
    CMP, JMP, JEQ, JNE, JLT, JGT, JLE, JGE,
    CALL, RET, HLT,
    LOAD, STORE,
    IMM,
    PRINT,
    PUSH, POP,
    NEW, SETFIELD, GETFIELD,
    ARR_NEW, ARR_GET, ARR_SET, ARR_LEN,
    SANCTION_CHECK,
    SQRT, ABS, FLOOR, CEIL, POW, SIN, COS, TAN,
    INIT_HEAVEN,
    MARK_DRAGONOID,
    SNAPSHOT,
    SIMM,  // nạp tham chiếu chuỗi: arg2 = chỉ số trong string pool
    REFREG,  // &x: dst = con trỏ thanh ghi arg2
    ELEMPTR,  // arg1 = &mảng[chỉ số]: arg2 = thanh ghi chứa id mảng, arg3 = thanh ghi chỉ số
    IMM64,    // nạp hằng 64 bit: arg2 = nửa cao (có dấu), arg3 = nửa thấp (32 bit không dấu)
};

struct Instruction {
    Opcode opcode;
    int arg1;
    int arg2;
    int arg3;
    // Số học i64: không cắt về 32 bit. Mặc định (false) là i32 như trước.
    bool wide = false;
    // origin_unsigned32: giá trị được coi là 0..2^32-1 (mask 32 bit). Chỉ các lệnh tiêu thụ
    // (CMP, DIV, MOD, SHR) đọc cờ này; số học khác đúng modulo 2^32 nên không cần.
    bool uns = false;

    Instruction(Opcode op, int a1 = 0, int a2 = 0, int a3 = 0)
        : opcode(op), arg1(a1), arg2(a2), arg3(a3) {}
};

// Giá trị VM: cặp (tag, n). Tag cho biết n là số nguyên, chỉ số chuỗi, con trỏ phần tử
// mảng, hay con trỏ thanh ghi. Số học chỉ chấp nhận Int; tham chiếu không bị trộn với số
// nên không còn rủi ro "số thường trùng dải tham chiếu". Handle (mảng, object, khối heap)
// vẫn là số nguyên thuần (tag Int).
enum class Tag : unsigned char { Int = 0, Str = 1, Elem = 2, Reg = 3 };

struct Value {
    Tag tag = Tag::Int;
    long long n = 0;

    constexpr Value() = default;
    // Ngầm từ số nguyên: tạo giá trị Int.
    constexpr Value(long long v) : tag(Tag::Int), n(v) {}
    constexpr Value(Tag t, long long v) : tag(t), n(v) {}

    // Lấy số thô (chỉ dùng khi chủ đích bỏ tag, ví dụ handle hoặc chỉ số).
    explicit operator long long() const { return n; }

    bool operator==(const Value& o) const { return tag == o.tag && n == o.n; }
    bool operator!=(const Value& o) const { return !(*this == o); }
};

// Tham chiếu chuỗi: n = chỉ số trong string pool.
inline Value make_string_ref(int pool_index) { return Value(Tag::Str, pool_index); }

// Chỉ số trong string pool nếu v là tham chiếu chuỗi hợp lệ, ngược lại -1.
inline int string_ref_index(Value v, std::size_t pool_size) {
    return (v.tag == Tag::Str && v.n >= 0 && v.n < static_cast<long long>(pool_size)) ? static_cast<int>(v.n) : -1;
}

// Con trỏ tới phần tử mảng (&a[i]): n = (id mảng << 32) + (i + bias). Bias 2^31 giữ phần chỉ số
// không mượn sang trường id khi p - n lùi qua 0.
constexpr long long kElemRefBias = 1LL << 31;
inline Value make_elem_ref(int array_id, long long index) {
    return Value(Tag::Elem, (static_cast<long long>(array_id) << 32) + (index + kElemRefBias));
}
inline bool is_elem_ref(Value v) { return v.tag == Tag::Elem; }
inline int elem_ref_array(Value v) { return static_cast<int>(v.n >> 32); }
inline long long elem_ref_index(Value v) { return (v.n & 0xFFFFFFFFLL) - kElemRefBias; }

// Con trỏ tới thanh ghi (&x): n = chỉ số thanh ghi.
inline bool is_reg_ref(Value v) { return v.tag == Tag::Reg; }

// Số học i32 (wrap-around như trước khi đổi sang 64 bit).
inline long long wrap_i32(long long v) {
    return static_cast<int>(static_cast<unsigned int>(static_cast<unsigned long long>(v)));
}
// i32 thì cắt về 32 bit; i64 (wide) giữ nguyên 64 bit.
inline Value cut(bool wide, long long v) { return Value(wide ? v : wrap_i32(v)); }
// Kết quả số học: lệnh unsigned cắt về 32 bit không dấu (0..2^32-1), còn lại như cut.
inline Value fin(const Instruction& in, long long v) {
    // u64 (uns + wide): giữ nguyên 64 bit; u32 (uns, không wide): cắt 32 bit không dấu.
    if (in.uns) return in.wide ? Value(v) : Value(v & 0xFFFFFFFFLL);
    return cut(in.wide, v);
}

}
