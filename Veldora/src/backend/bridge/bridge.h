#pragma once
#include "../../frontend/ast/ast.h"
#include "../../../Veldanava/compiler/public/bridge.h"
#include <unordered_map>
#include <string>
#include <vector>

namespace veldora {

// Sinh bytecode của Veldanava VM từ AST Veldora.
//
// Phân vùng thanh ghi (VM có 128 thanh ghi):
//   R0        : giá trị trả về của hàm
//   R1..R15   : tham số khi CALL native (chỉ tồn tại trong lúc gọi)
//   R16..R63  : biến (top-level hoặc cục bộ của hàm), cấp phát theo tên
//   R64..R127 : thanh ghi tạm; được reset ở đầu mỗi câu lệnh
//
// Hàm do người dùng định nghĩa (`func`) được đặt ở đầu bytecode, sau một JMP.
// Gọi hàm theo quy ước của VM: SNAPSHOT (chụp register window) → ghi tham số
// vào thanh ghi tham số → CALL. RET khôi phục window của caller, nên hàm chỉ
// thấy tham số và biến cục bộ của chính nó.
class BridgeCompiler {
public:
    BridgeCompiler();
    std::vector<vm::Instruction> compile(ProgramNode* program, std::vector<std::string>& out_strings);

private:
    static constexpr int kVarBase = 16;
    static constexpr int kVarEnd = 64;
    static constexpr int kTempBase = 64;
    static constexpr int kTempEnd = 128;

    struct UserFunc {
        int address = -1;
        std::vector<int> param_regs;
        std::unordered_map<std::string, int> var_regs;  // biến của riêng hàm này
        int next_var = kVarBase;
    };
    struct PendingCall {
        int pos;
        std::string name;
        int result_reg;
        int argc;
    };

    int next_var_ = kVarBase;
    int next_temp_ = kTempBase;
    std::unordered_map<std::string, int> var_regs_;
    std::unordered_map<std::string, UserFunc> user_funcs_;
    std::vector<PendingCall> pending_calls_;

    void reset_temps() { next_temp_ = kTempBase; }
    int alloc_temp();
    int get_var_reg(const std::string& name);

    int compile_expr(ExprNode* node, veldora::BytecodeBuilder& bb);
    void compile_stmt(StmtNode* node, veldora::BytecodeBuilder& bb);
    void compile_block(BlockNode* block, veldora::BytecodeBuilder& bb);
    void compile_function_body(const std::string& name, FuncDeclNode* fn, veldora::BytecodeBuilder& bb);
};

}
