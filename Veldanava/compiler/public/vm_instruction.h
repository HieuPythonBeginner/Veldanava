#pragma once
// Header public: chỉ chuyển tiếp tới định nghĩa duy nhất của Instruction/Opcode.
// Không được sao chép định nghĩa ở đây: hai bản lệch nhau làm bytecode sai opcode
// và object VirtualMachine sai bố cục (ODR), gây crash.
#include "../src/backend/vm/instruction.h"
