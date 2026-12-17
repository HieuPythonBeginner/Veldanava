#include "bridge.h"
#include <stdexcept>

namespace veldora {

namespace {

// Lệnh nhảy có đích chưa biết: trả về vị trí để vá sau.
int emit_pending_jump(veldora::BytecodeBuilder& bb, vm::Opcode op, int reg) {
    int pos = bb.current_size();
    bb.emit(op, reg, 0, 0);
    return pos;
}

void patch_jump_to(veldora::BytecodeBuilder& bb, int pos, vm::Opcode op, int reg, int target) {
    bb.patch_instruction(pos, op, reg, target, 0);
}

// Jump-if-cond khi so sánh (CMP a, b) đã được phát: ánh xạ toán tử sang lệnh nhảy.
vm::Opcode compare_jump_for(const std::string& op) {
    if (op == "equals") return vm::Opcode::JEQ;
    if (op == "not_equals") return vm::Opcode::JNE;
    if (op == "less_than") return vm::Opcode::JLT;
    if (op == "greater_than") return vm::Opcode::JGT;
    if (op == "less_or_equal") return vm::Opcode::JLE;
    return vm::Opcode::JGE;  // greater_or_equal
}

}  // namespace

BridgeCompiler::BridgeCompiler() = default;

int BridgeCompiler::alloc_temp() {
    if (next_temp_ >= kTempEnd) {
        throw std::runtime_error("expression too complex: out of temporary registers");
    }
    return next_temp_++;
}

int BridgeCompiler::get_var_reg(const std::string& name) {
    auto it = var_regs_.find(name);
    if (it != var_regs_.end()) return it->second;
    if (next_var_ >= kVarEnd) {
        throw std::runtime_error("too many variables: limit is " + std::to_string(kVarEnd - kVarBase));
    }
    int r = next_var_++;
    var_regs_[name] = r;
    return r;
}

int BridgeCompiler::compile_expr(ExprNode* node, veldora::BytecodeBuilder& bb) {
    switch (node->kind) {
        case NodeKind::NumberExpr: {
            auto* n = static_cast<NumberExprNode*>(node);
            int r = alloc_temp();
            bb.emit(vm::Opcode::IMM, r, n->value);
            return r;
        }
        case NodeKind::StringExpr: {
            auto* s = static_cast<StringExprNode*>(node);
            int r = alloc_temp();
            int str_idx = bb.add_string(s->value);
            bb.emit(vm::Opcode::SIMM, r, str_idx);
            return r;
        }
        case NodeKind::IdentExpr: {
            auto* id = static_cast<IdentExprNode*>(node);
            int r = alloc_temp();
            int var_reg = get_var_reg(id->name);
            bb.emit(vm::Opcode::MOV, r, var_reg);
            return r;
        }
        case NodeKind::BinaryExpr: {
            auto* b = static_cast<BinaryExprNode*>(node);
            if (b->op == "add" || b->op == "subtract" ||
                b->op == "multiply" || b->op == "divide") {
                int left_reg = compile_expr(b->left.get(), bb);
                int right_reg = compile_expr(b->right.get(), bb);
                int result_reg = alloc_temp();
                if (b->op == "add") {
                    bb.emit(vm::Opcode::ADD, result_reg, left_reg, right_reg);
                } else if (b->op == "subtract") {
                    bb.emit(vm::Opcode::SUB, result_reg, left_reg, right_reg);
                } else if (b->op == "multiply") {
                    bb.emit(vm::Opcode::MUL, result_reg, left_reg, right_reg);
                } else {
                    bb.emit(vm::Opcode::DIV, result_reg, left_reg, right_reg);
                }
                return result_reg;
            }

            if (b->op == "equals" || b->op == "not_equals" ||
                b->op == "less_than" || b->op == "greater_than" ||
                b->op == "less_or_equal" || b->op == "greater_or_equal") {
                int left_reg = compile_expr(b->left.get(), bb);
                int right_reg = compile_expr(b->right.get(), bb);
                int result_reg = alloc_temp();
                // result = 1; nếu điều kiện SAI thì result = 0.
                bb.emit(vm::Opcode::IMM, result_reg, 1);
                bb.emit(vm::Opcode::CMP, left_reg, right_reg);
                int jump = emit_pending_jump(bb, compare_jump_for(b->op), 0);  // nhảy khi ĐÚNG
                bb.emit(vm::Opcode::IMM, result_reg, 0);
                // Đích nhảy là vị trí ngay sau nhánh "SAI".
                int end = bb.current_size();
                patch_jump_to(bb, jump, compare_jump_for(b->op), 0, end);
                return result_reg;
            }

            if (b->op == "and" || b->op == "or") {
                // Chuẩn hóa về 0/1 rồi kết hợp; so với 0 bằng thanh ghi tạm = 0.
                int left_reg = compile_expr(b->left.get(), bb);
                int right_reg = compile_expr(b->right.get(), bb);
                int zero = alloc_temp();
                bb.emit(vm::Opcode::IMM, zero, 0);
                int result_reg = alloc_temp();
                bb.emit(vm::Opcode::IMM, result_reg, 0);
                if (b->op == "and") {
                    // Sai nếu left == 0 hoặc right == 0.
                    bb.emit(vm::Opcode::CMP, left_reg, zero);
                    int j1 = emit_pending_jump(bb, vm::Opcode::JEQ, 0);
                    bb.emit(vm::Opcode::CMP, right_reg, zero);
                    int j2 = emit_pending_jump(bb, vm::Opcode::JEQ, 0);
                    bb.emit(vm::Opcode::IMM, result_reg, 1);
                    int end = bb.current_size();
                    patch_jump_to(bb, j1, vm::Opcode::JEQ, 0, end);
                    patch_jump_to(bb, j2, vm::Opcode::JEQ, 0, end);
                } else {
                    // Đúng nếu left != 0; ngược lại đúng nếu right != 0.
                    bb.emit(vm::Opcode::CMP, left_reg, zero);
                    int j_true = emit_pending_jump(bb, vm::Opcode::JNE, 0);
                    bb.emit(vm::Opcode::CMP, right_reg, zero);
                    int j_false = emit_pending_jump(bb, vm::Opcode::JEQ, 0);
                    int true_pos = bb.current_size();
                    bb.emit(vm::Opcode::IMM, result_reg, 1);
                    int end = bb.current_size();
                    patch_jump_to(bb, j_true, vm::Opcode::JNE, 0, true_pos);
                    patch_jump_to(bb, j_false, vm::Opcode::JEQ, 0, end);
                }
                return result_reg;
            }

            throw std::runtime_error("Unknown binary operator: " + b->op);
        }
        case NodeKind::UnaryExpr: {
            auto* u = static_cast<UnaryExprNode*>(node);
            int val_reg = compile_expr(u->operand.get(), bb);
            if (u->op == "add") {
                return val_reg;
            }
            int zero = alloc_temp();
            bb.emit(vm::Opcode::IMM, zero, 0);
            int result_reg = alloc_temp();
            if (u->op == "subtract") {
                // -x = 0 - x
                bb.emit(vm::Opcode::SUB, result_reg, zero, val_reg);
            } else if (u->op == "not") {
                // not x = 1 nếu x == 0, ngược lại 0. Mặc định 0; x != 0 thì nhảy qua.
                bb.emit(vm::Opcode::IMM, result_reg, 0);
                bb.emit(vm::Opcode::CMP, val_reg, zero);
                int j = emit_pending_jump(bb, vm::Opcode::JNE, 0);
                bb.emit(vm::Opcode::IMM, result_reg, 1);
                int end = bb.current_size();
                patch_jump_to(bb, j, vm::Opcode::JNE, 0, end);
            } else {
                throw std::runtime_error("Unknown unary operator: " + u->op);
            }
            return result_reg;
        }
        case NodeKind::CallExpr: {
            auto* c = static_cast<CallExprNode*>(node);
            std::vector<int> arg_regs;
            for (auto& arg : c->args) {
                arg_regs.push_back(compile_expr(arg.get(), bb));
            }
            auto uf = user_funcs_.find(c->callee);
            if (uf != user_funcs_.end()) {
                // Hàm người dùng: SNAPSHOT window, ghi tham số vào thanh ghi tham số, CALL.
                if (arg_regs.size() != uf->second.param_regs.size()) {
                    throw std::runtime_error("function '" + c->callee + "' expects " +
                                             std::to_string(uf->second.param_regs.size()) +
                                             " argument(s), got " + std::to_string(arg_regs.size()));
                }
                bb.emit(vm::Opcode::SNAPSHOT);
                for (size_t i = 0; i < arg_regs.size(); i++) {
                    bb.emit(vm::Opcode::MOV, uf->second.param_regs[i], arg_regs[i]);
                }
                int result_reg = alloc_temp();
                int pos = bb.current_size();
                bb.emit(vm::Opcode::CALL, result_reg, 0, (int)arg_regs.size());  // đích vá sau
                pending_calls_.push_back({pos, c->callee, result_reg, (int)arg_regs.size()});
                return result_reg;
            }
            // Native: đối số vào R1..R15, đích là tham chiếu chuỗi (âm).
            if (arg_regs.size() > 15) {
                throw std::runtime_error("too many call arguments: limit is 15");
            }
            for (int i = 0; i < (int)arg_regs.size(); i++) {
                bb.emit(vm::Opcode::MOV, i + 1, arg_regs[i]);
            }
            int result_reg = alloc_temp();
            int str_idx = bb.add_string(c->callee);
            bb.emit(vm::Opcode::CALL, result_reg, -1 - str_idx, (int)arg_regs.size());  // native: đích = -1 - chỉ số pool
            return result_reg;
        }
        default:
            throw std::runtime_error("Unknown expression kind in bridge");
    }
}

void BridgeCompiler::compile_stmt(StmtNode* node, veldora::BytecodeBuilder& bb) {
    reset_temps();  // giá trị tạm không sống qua ranh giới câu lệnh
    switch (node->kind) {
        case NodeKind::LetStmt: {
            auto* s = static_cast<LetStmtNode*>(node);
            int value_reg = compile_expr(s->value.get(), bb);
            int var_reg = get_var_reg(s->name);
            bb.emit(vm::Opcode::MOV, var_reg, value_reg);
            break;
        }
        case NodeKind::SayStmt: {
            auto* s = static_cast<SayStmtNode*>(node);
            if (s->value) {
                int val_reg = compile_expr(s->value.get(), bb);
                bb.emit(vm::Opcode::PRINT, val_reg, 0);
            }
            break;
        }
        case NodeKind::IfStmt: {
            auto* s = static_cast<IfStmtNode*>(node);
            int cond_reg = compile_expr(s->condition.get(), bb);
            int zero = alloc_temp();
            bb.emit(vm::Opcode::IMM, zero, 0);
            bb.emit(vm::Opcode::CMP, cond_reg, zero);
            // cond == 0 → nhánh else (hoặc cuối nếu không có else).
            int to_else = emit_pending_jump(bb, vm::Opcode::JEQ, 0);
            compile_block(s->then_block.get(), bb);
            int to_end = emit_pending_jump(bb, vm::Opcode::JMP, 0);
            int else_start = bb.current_size();
            if (s->else_block) {
                compile_block(s->else_block.get(), bb);
            }
            int end = bb.current_size();
            patch_jump_to(bb, to_else, vm::Opcode::JEQ, 0, else_start);
            patch_jump_to(bb, to_end, vm::Opcode::JMP, 0, end);
            break;
        }
        case NodeKind::WhileStmt: {
            auto* s = static_cast<WhileStmtNode*>(node);
            int loop_start = bb.current_size();
            int cond_reg = compile_expr(s->condition.get(), bb);
            int zero = alloc_temp();
            bb.emit(vm::Opcode::IMM, zero, 0);
            bb.emit(vm::Opcode::CMP, cond_reg, zero);
            int to_end = emit_pending_jump(bb, vm::Opcode::JEQ, 0);
            compile_block(s->body.get(), bb);
            bb.emit(vm::Opcode::JMP, 0, loop_start, 0);
            int end = bb.current_size();
            patch_jump_to(bb, to_end, vm::Opcode::JEQ, 0, end);
            break;
        }
        case NodeKind::FuncDecl: {
            // Hàm top-level được biên dịch riêng trong compile(); tới đây tức là lồng nhau.
            auto* s = static_cast<FuncDeclNode*>(node);
            throw std::runtime_error("func '" + s->name + "' must be defined at top level");
        }
        case NodeKind::ReturnStmt: {
            auto* s = static_cast<ReturnStmtNode*>(node);
            if (s->value) {
                int val_reg = compile_expr(s->value.get(), bb);
                bb.emit(vm::Opcode::MOV, 0, val_reg);
            }
            bb.emit(vm::Opcode::RET);
            break;
        }
        case NodeKind::ExprStmt: {
            auto* s = static_cast<ExprStmtNode*>(node);
            compile_expr(s->expression.get(), bb);
            break;
        }
        default:
            break;
    }
}

void BridgeCompiler::compile_block(BlockNode* block, veldora::BytecodeBuilder& bb) {
    for (auto& stmt : block->statements) {
        compile_stmt(stmt.get(), bb);
    }
}

void BridgeCompiler::compile_function_body(const std::string& name, FuncDeclNode* fn, veldora::BytecodeBuilder& bb) {
    UserFunc& info = user_funcs_[name];
    info.address = bb.current_size();
    // Biến của hàm: dùng bảng riêng, không thấy biến top-level.
    var_regs_ = info.var_regs;
    next_var_ = info.next_var;
    if (fn->body) compile_block(fn->body.get(), bb);
    // Kết thúc không có return: trả về 0.
    bb.emit(vm::Opcode::IMM, 0, 0);
    bb.emit(vm::Opcode::RET);
}

std::vector<vm::Instruction> BridgeCompiler::compile(ProgramNode* program, std::vector<std::string>& out_strings) {
    // Reset trạng thái (một BridgeCompiler có thể dùng lại).
    user_funcs_.clear();
    pending_calls_.clear();
    var_regs_.clear();
    next_var_ = kVarBase;

    veldora::BytecodeBuilder bb;

    // 1. Khai báo hàm: cấp thanh ghi tham số trong bảng biến riêng của từng hàm.
    std::vector<FuncDeclNode*> funcs;
    for (auto& stmt : program->statements) {
        if (stmt->kind != NodeKind::FuncDecl) continue;
        auto* fn = static_cast<FuncDeclNode*>(stmt.get());
        if (user_funcs_.count(fn->name)) {
            throw std::runtime_error("function '" + fn->name + "' is defined twice");
        }
        UserFunc info;
        var_regs_.clear();
        next_var_ = kVarBase;
        for (const auto& p : fn->params) {
            info.param_regs.push_back(get_var_reg(p));
        }
        info.var_regs = var_regs_;
        info.next_var = next_var_;
        user_funcs_[fn->name] = info;
        funcs.push_back(fn);
    }

    // 2. Nhảy qua thân hàm tới đoạn lệnh top-level.
    int entry_jump = bb.current_size();
    bb.emit(vm::Opcode::JMP, 0, 0, 0);

    // 3. Thân hàm.
    for (auto* fn : funcs) {
        compile_function_body(fn->name, fn, bb);
    }

    // 4. Lệnh top-level.
    bb.patch_instruction(entry_jump, vm::Opcode::JMP, 0, bb.current_size(), 0);
    var_regs_.clear();
    next_var_ = kVarBase;
    for (auto& stmt : program->statements) {
        if (stmt->kind == NodeKind::FuncDecl) continue;
        compile_stmt(stmt.get(), bb);
    }

    // 5. Vá đích CALL của hàm người dùng.
    for (const auto& pc : pending_calls_) {
        bb.patch_instruction(pc.pos, vm::Opcode::CALL, pc.result_reg,
                             user_funcs_.at(pc.name).address, pc.argc);
    }

    out_strings = bb.strings();
    return bb.bytecode();
}

}
