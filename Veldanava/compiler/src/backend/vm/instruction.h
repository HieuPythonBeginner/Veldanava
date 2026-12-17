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
};

struct Instruction {
    Opcode opcode;
    int arg1;
    int arg2;
    int arg3;

    Instruction(Opcode op, int a1 = 0, int a2 = 0, int a3 = 0)
        : opcode(op), arg1(a1), arg2(a2), arg3(a3) {}
};

// Tham chiếu chuỗi: giá trị trong thanh ghi / đích CALL native = kStringRefBase + chỉ số
// trong string pool. Dùng đáy dải int32 để số nguyên thông thường (kể cả 1000 hay số
// âm nhỏ) không bị hiểu nhầm là chuỗi. Địa chỉ hàm người dùng trong CALL luôn >= 0.
constexpr int kStringRefBase = std::numeric_limits<int>::min();

inline int make_string_ref(int pool_index) { return kStringRefBase + pool_index; }

// Chỉ số trong string pool nếu v là tham chiếu hợp lệ, ngược lại -1.
inline int string_ref_index(int v, std::size_t pool_size) {
    long long idx = static_cast<long long>(v) - kStringRefBase;
    return (idx >= 0 && idx < static_cast<long long>(pool_size)) ? static_cast<int>(idx) : -1;
}

}
