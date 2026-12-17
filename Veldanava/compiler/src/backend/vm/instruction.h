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

    Instruction(Opcode op, int a1 = 0, int a2 = 0, int a3 = 0)
        : opcode(op), arg1(a1), arg2(a2), arg3(a3) {}
};

// Giá trị VM (thanh ghi, mảng, khối bộ nhớ) là 64 bit để có chỗ riêng cho tham chiếu chuỗi.
// Số nguyên i64 có thể nhận mọi giá trị 64 bit, nên tham chiếu được đặt sát đỉnh dải i64
// (~9.1e18) để hiếm khi trùng với số thường. Đây là GIẢM rủi ro, không loại bỏ: số đúng
// bằng vùng này vẫn bị hiểu nhầm là tham chiếu. Loại hẳn cần tag kiểu riêng cho thanh ghi (TODO).
// Tham chiếu chuỗi = kStringRefBase + chỉ số pool.
using Value = long long;
constexpr Value kStringRefBase = Value(0x7E57) << 48;

inline Value make_string_ref(int pool_index) { return kStringRefBase + pool_index; }

// Chỉ số trong string pool nếu v là tham chiếu hợp lệ, ngược lại -1.
inline int string_ref_index(Value v, std::size_t pool_size) {
    Value idx = v - kStringRefBase;
    return (idx >= 0 && idx < static_cast<Value>(pool_size)) ? static_cast<int>(idx) : -1;
}

// Con trỏ tới phần tử mảng (&a[i]). Mã hóa: kElemRefBase + (id mảng << 32) + (i + kElemRefBias).
// Bias 2^31 giữ phần chỉ số không bao giờ mượn sang trường id khi p - n lùi qua 0.
// Dải riêng [kElemRefBase, kElemRefBase + 2^48), nằm ngay sau dải tham chiếu chuỗi.
constexpr Value kElemRefBase = Value(0x7E58) << 48;
constexpr Value kElemRefBias = Value(1) << 31;
inline Value make_elem_ref(int array_id, Value index) {
    return kElemRefBase + (static_cast<Value>(array_id) << 32) + (index + kElemRefBias);
}
inline bool is_elem_ref(Value v) { return v >= kElemRefBase && v < kElemRefBase + (Value(1) << 48); }
inline int elem_ref_array(Value v) { return static_cast<int>((v - kElemRefBase) >> 32); }
inline Value elem_ref_index(Value v) { return ((v - kElemRefBase) & 0xFFFFFFFFLL) - kElemRefBias; }

// Số học i32 (wrap-around như trước khi đổi sang 64 bit).
inline Value wrap_i32(Value v) {
    return static_cast<Value>(static_cast<int>(static_cast<unsigned int>(static_cast<unsigned long long>(v))));
}
// i32 thì cắt về 32 bit; i64 (wide) giữ nguyên 64 bit.
inline Value cut(bool wide, Value v) { return wide ? v : wrap_i32(v); }

}
