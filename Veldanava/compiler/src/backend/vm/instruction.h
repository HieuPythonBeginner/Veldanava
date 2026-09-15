#pragma once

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

}