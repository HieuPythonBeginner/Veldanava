#include "codegen.h"
#include "frontend/module/module_loader.h"
#include "vm/instruction.h"
#include "vm/vm.h"
#include "frontend/lexer/char_literal.h"
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include "middle/typechecker/typechecker.h"

namespace codegen {

static std::string required_module_for_function(const std::string& name);

int CodeGenerator::add_string(const std::string& s) {
    // Trả về CHỈ SỐ trong string pool (không phải tham chiếu giá trị).
    // Cách dùng: SIMM nạp chuỗi; CALL native mã hóa đích = -1 - chỉ số; NEW dùng trực tiếp.
    auto it = string_indices_.find(s);
    if (it != string_indices_.end()) return it->second;
    int idx = static_cast<int>(string_pool_.size());
    string_pool_.push_back(s);
    string_indices_[s] = idx;
    return idx;
}

void CodeGenerator::incorporate_module(const std::string& module) {
    incorporated_modules_.insert(module);
}

// Mẫu recognition -> hàm native kiểm tra tag và hàm lấy giá trị ra.
// Option: existent / void. Result: fulfilled / breached.
static std::string recognition_test_fn(const std::string& ctor) {
    if (ctor == "existent") return "has_essence";
    if (ctor == "void") return "is_void";
    if (ctor == "fulfilled") return "is_sanctioned";
    return "is_breached";  // breached
}

static std::string recognition_unwrap_fn(const std::string& ctor) {
    if (ctor == "fulfilled") return "unseal_virtue";
    if (ctor == "breached") return "unseal_error";
    return "unseal";  // existent
}

bool CodeGenerator::is_module_function_available(const std::string& name) const {
    std::string module = required_module_for_function(name);
    if (module.empty()) return true;
    return incorporated_modules_.find(module) != incorporated_modules_.end();
}

std::string CodeGenerator::method_key(const std::string& class_name, const std::string& method_name) const {
    return class_name + "<->" + method_name;
}

static bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

static std::string base_type(const std::string& type) {
    std::string current = type;
    while (starts_with(current, "spatial_link_core_to ") || starts_with(current, "bond ")) {
        current = current.substr(starts_with(current, "spatial_link_core_to ") ? 21 : 5);
    }
    return current;
}

static std::string plain_type(const std::string& t);
static bool is_i64_array(const std::string& t) { return t == "origin_integer64[]" || t == "array[origin_integer64]"; }

std::vector<vm::Instruction> CodeGenerator::generate(ast::ProgramNode* program) {
    auto reset_pass_state = [&]() {
        instructions_.clear();
        // r0 = giá trị trả về; r1..r15 = khu scratch cho đối số native-call.
        // Biến và frame hàm bắt đầu từ r16 trở đi.
        next_reg_ = 16;
        var_high_water_ = 16;
        frame_base_ = 16;
        next_array_id_ = 0;
        var_regs_.clear();
        wide_regs_.clear();
        narrow_regs_.clear();
        wide_arr_regs_.clear();
        uns_regs_.clear();
        break_patches_.clear();
        continue_patches_.clear();
        loop_depth_ = 0;
        switch_depth_ = 0;
        string_pool_.clear();
        string_indices_.clear();
        incorporated_modules_.clear();
        incorporated_selective_.clear();
        class_names_.clear();
        class_fields_.clear();
        field_indices_.clear();
        dragonoid_var_names_.clear();
        dragonoid_var_regs_.clear();
        // KHÔNG clear function_table_ / function_param_regs_ ở đây:
        // pass B cần giữ bảng seed từ pass A để resolve hàm định nghĩa sau.
        var_scope_stack_.clear();
        var_scope_stack_.push_back(var_regs_);
        globals_by_name_.clear();
        global_next_ = 0;
        declaring_global_ = false;
        stack_ptr_regs_.clear();
    };

    func_ret_type_.clear();
    func_param_types_.clear();
    for (auto& stmt : program->statements) {
        if (stmt->kind == ast::NodeKind::FuncDef) {
            auto* f = static_cast<ast::FuncDefNode*>(stmt.get());
            func_ret_type_[f->name] = plain_type(f->return_type);
            std::vector<std::string> pts;
            for (auto& p : f->params) pts.push_back(plain_type(p.second));
            func_param_types_[f->name] = pts;
        } else if (stmt->kind == ast::NodeKind::GenesisDecl) {
            auto* d = static_cast<ast::GenesisDeclNode*>(stmt.get());
            if (d->kind != "invoke") continue;
            func_ret_type_[d->name] = plain_type(d->return_type);
            std::vector<std::string> pts;
            for (auto& p : d->params) pts.push_back(plain_type(p.second));
            func_param_types_[d->name] = pts;
        }
    }

    auto run_pass = [&]() {
        reset_pass_state();

        // 1. Biến global được sinh trước bootstrap để initializer chạy trước main.
        for (auto& stmt : program->statements) {
            bool is_global_var = (stmt->kind == ast::NodeKind::VarDecl);
            if (!is_global_var && stmt->kind == ast::NodeKind::GenesisDecl) {
                auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
                is_global_var = (decl->kind == "vessel_of_creation");
            }
            if (is_global_var) {
                declaring_global_ = true;
                gen_stmt(stmt.get());
                declaring_global_ = false;
            }
        }

        // 2. Bootstrap entry point: CALL main; HLT. Địa chỉ main được
        // resolve từ pass trước (0 ở pass đầu — bytecode đó bị bỏ).
        if (known_user_functions_.count("main")) {
            auto it = function_table_.find("main");
            int target = it != function_table_.end() ? it->second : 0;
            emit(vm::Opcode::SNAPSHOT);
            emit(vm::Opcode::CALL, 0, target, 0);
            emit(vm::Opcode::HLT);
        }

        // 3. Các statement còn lại theo thứ tự nguồn (Sanction/hàm/class/module).
        for (auto& stmt : program->statements) {
            bool is_global_var = false;
            if (stmt->kind == ast::NodeKind::VarDecl) {
                // `genesis let x = ...;` ở top-level là VarDeclNode.
                is_global_var = true;
            } else if (stmt->kind == ast::NodeKind::GenesisDecl) {
                auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
                is_global_var = (decl->kind == "vessel_of_creation");
            }
            if (is_global_var) continue;
            gen_stmt(stmt.get());
        }

        instructions_.emplace_back(vm::Opcode::HLT);
    };

    // ==== Pre-pass: thu thập class + tên các hàm do người dùng định nghĩa ====
    for (auto& stmt : program->statements) {
        if (stmt->kind == ast::NodeKind::GenesisDecl) {
            auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
            if (decl->kind == "genus" || decl->kind == "composaggregate") {
                collect_class_decl(decl);
            }
        }
    }
    known_user_functions_.clear();
    for (auto& stmt : program->statements) {
        if (stmt->kind == ast::NodeKind::GenesisDecl) {
            auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
            if (decl->kind == "invoke") {
                known_user_functions_.insert(decl->name);
            } else if ((decl->kind == "genus" || decl->kind == "composaggregate") &&
                       decl->body && decl->body->kind == ast::NodeKind::Block) {
                auto* block = static_cast<ast::BlockNode*>(decl->body.get());
                for (auto& m : block->statements) {
                    if (m->kind == ast::NodeKind::FuncDef) {
                        known_user_functions_.insert(method_key(decl->name, static_cast<ast::FuncDefNode*>(m.get())->name));
                    } else if (m->kind == ast::NodeKind::GenesisDecl &&
                               static_cast<ast::GenesisDeclNode*>(m.get())->kind == "invoke") {
                        known_user_functions_.insert(method_key(decl->name, static_cast<ast::GenesisDeclNode*>(m.get())->name));
                    }
                }
            }
        } else if (stmt->kind == ast::NodeKind::FuncDef) {
            auto* fdef = static_cast<ast::FuncDefNode*>(stmt.get());
            if (!fdef->is_extern) known_user_functions_.insert(fdef->name);  // extern: gọi như native (dlsym)
        } else if (stmt->kind == ast::NodeKind::NamespaceDecl) {
            auto* ns = static_cast<ast::NamespaceDeclNode*>(stmt.get());
            for (auto& child : ns->body) {
                if (child->kind == ast::NodeKind::FuncDef) {
                    auto* func = static_cast<ast::FuncDefNode*>(child.get());
                    known_user_functions_.insert(ns->name + "<->" + func->name);
                    if (func->is_exported) known_user_functions_.insert(func->name);
                }
            }
        }
    }

    // ==== Pass A: sinh bytecode để ghi nhận địa chỉ hàm + param registers ====
    function_table_.clear();
    function_param_regs_.clear();
    run_pass();
    auto table_a = function_table_;
    auto params_a = function_param_regs_;

    // ==== Pass B: sinh lại với đầy đủ bảng — gọi hàm định nghĩa sau vẫn resolve ====
    function_table_ = table_a;
    function_param_regs_ = params_a;
    run_pass();

    return instructions_;
}

int CodeGenerator::emit(vm::Opcode op, int a1, int a2, int a3) {
    int pos = static_cast<int>(instructions_.size());
    instructions_.emplace_back(op, a1, a2, a3);
    return pos;
}

int CodeGenerator::emit_jmp(vm::Opcode op, int target) {
    int pos = static_cast<int>(instructions_.size());
    instructions_.emplace_back(op, 0, target, 0);
    return pos;
}

void CodeGenerator::patch(int pos, int target) {
    if (pos >= 0 && pos < (int)instructions_.size()) {
        instructions_[pos].arg2 = target;
    }
}

int CodeGenerator::current_pos() const {
    return static_cast<int>(instructions_.size());
}

static int lookup_var(const std::vector<std::unordered_map<std::string, int>>& stack, const std::string& name) {
    for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
        auto f = it->find(name);
        if (f != it->end()) return f->second;
    }
    return -1;
}

// mod::fn có bản native trong VM: gọi native, KHÔNG chạy thân của module.
// Thân module (ví dụ chain<->cardinality trả 0) chỉ là đặc tả; nếu chạy sẽ sai âm thầm.
static bool routes_to_native(const std::string& name) {
    return name.find("<->") != std::string::npos && ::typechecker::is_native_registered(name);
}

static std::string required_module_for_function(const std::string& name) {
    if (name == "sin" || name == "cos" || name == "tan" || name == "sqrt" ||
        name == "abs" || name == "floor" || name == "ceil" || name == "pow" ||
        name == "min" || name == "max") {
        return "math";
    }
    // Tên ngắn của hàm module. `cardinality` và `rune_fusion` không có ở đây vì đã là builtin
    // dùng chung (đếm mảng, nối chuỗi); chỉ dùng dạng đủ tên chain<->... cho chúng.
    if (name == "receive_line" || name == "inscribe_archive" || name == "read_archive" ||
        name == "inscribe_bytes" || name == "inscribe_heap") {
        return "revelation";
    }
    if (name == "rune_at" || name == "concordance" || name == "fragment" || name == "seek_rune") {
        return "chain";
    }
    return "";
}

// Đọc vế trái của gán ghép. Với a[i], obj/index được tính đúng một lần và trả qua tham số
// để ghi lại bằng ARR_SET sau khi tính toán.
int CodeGenerator::gen_compound_read(ast::Node* left, int& obj_reg, int& index_reg) {
    if (left->kind != ast::NodeKind::IndexExpr) return gen_expr(left);
    auto* ix = static_cast<ast::IndexExprNode*>(left);
    obj_reg = gen_expr(ix->object.get());
    index_reg = gen_expr(ix->index.get());
    int r = next_reg_++;
    emit(vm::Opcode::ARR_GET, obj_reg, index_reg, r);
    return r;
}

int CodeGenerator::emit_condition_jump(ast::Node* condition) {
    // Chỉ toán tử so sánh được sinh CMP + nhảy trực tiếp. Toán tử khác (and/or, số học)
    // phải đánh giá cả biểu thức rồi so với 0; xử lý từng vế riêng sẽ bỏ qua toán tử.
    auto is_comparison = [](ast::BinaryOp op) {
        return op == ast::BinaryOp::Lt || op == ast::BinaryOp::Gt || op == ast::BinaryOp::Le ||
               op == ast::BinaryOp::Ge || op == ast::BinaryOp::Eq || op == ast::BinaryOp::Ne;
    };
    if (condition->kind == ast::NodeKind::BinaryExpr &&
        is_comparison(static_cast<ast::BinaryExprNode*>(condition)->op)) {
        auto* bin = static_cast<ast::BinaryExprNode*>(condition);
        bool uns_cond = is_uns_op(bin);
        bool u64_cond = uns_cond && (is_u64(bin->left.get()) || is_u64(bin->right.get()));
        bool wide_cond = u64_cond || (!uns_cond && (is_wide(bin->left.get()) || is_wide(bin->right.get())));
        if (wide_cond) ++wide_ctx_;
        if (uns_cond) ++uns_ctx_;
        if (u64_cond) ++uns64_ctx_;
        int left_reg = gen_expr(bin->left.get());
        int right_reg = gen_expr(bin->right.get());
        if (wide_cond) --wide_ctx_;
        if (uns_cond) --uns_ctx_;
        if (u64_cond) --uns64_ctx_;

        switch (bin->op) {
            case ast::BinaryOp::Lt:
                emit(vm::Opcode::CMP, left_reg, right_reg, 0); instructions_.back().uns = uns_cond; instructions_.back().wide = u64_cond;
                return emit_jmp(vm::Opcode::JGE, 0);
            case ast::BinaryOp::Gt:
                emit(vm::Opcode::CMP, left_reg, right_reg, 0); instructions_.back().uns = uns_cond; instructions_.back().wide = u64_cond;
                return emit_jmp(vm::Opcode::JLE, 0);
            case ast::BinaryOp::Le:
                emit(vm::Opcode::CMP, left_reg, right_reg, 0); instructions_.back().uns = uns_cond; instructions_.back().wide = u64_cond;
                return emit_jmp(vm::Opcode::JGT, 0);
            case ast::BinaryOp::Ge:
                emit(vm::Opcode::CMP, left_reg, right_reg, 0); instructions_.back().uns = uns_cond; instructions_.back().wide = u64_cond;
                return emit_jmp(vm::Opcode::JLT, 0);
            case ast::BinaryOp::Eq:
                emit(vm::Opcode::CMP, left_reg, right_reg, 0); instructions_.back().uns = uns_cond; instructions_.back().wide = u64_cond;
                return emit_jmp(vm::Opcode::JNE, 0);
            case ast::BinaryOp::Ne:
                emit(vm::Opcode::CMP, left_reg, right_reg, 0); instructions_.back().uns = uns_cond; instructions_.back().wide = u64_cond;
                return emit_jmp(vm::Opcode::JEQ, 0);
            default:
                break;  // không xảy ra: đã lọc toán tử so sánh ở trên
        }
    }

    int reg = gen_expr(condition);
    int zero_reg = next_reg_++;
    emit(vm::Opcode::IMM, zero_reg, 0, 0);
    emit(vm::Opcode::CMP, reg, zero_reg, 0);
    return emit_jmp(vm::Opcode::JEQ, 0);
}

void CodeGenerator::push_scope() {
    var_scope_stack_.push_back({});
}

void CodeGenerator::pop_scope() {
    if (var_scope_stack_.size() > 1) {
        var_scope_stack_.pop_back();
    }
}

static std::string plain_type(const std::string& t) {
    return t.compare(0, 5, "bond ") == 0 ? t.substr(5) : t;
}

// Biểu thức có độ rộng i64 không? Dựa trên: literal ngoài dải i32, biến kiểu i64,
// kết quả hàm kiểu i64, và số học có toán hạng i64. So sánh và && || luôn cho bool.
bool CodeGenerator::is_wide_nolit(ast::Node* n) {
    bool saved = count_lit_;
    count_lit_ = false;
    bool r = is_wide(n);
    count_lit_ = saved;
    return r;
}

// origin_unsigned32: biến/hàm/số học kiểu u32. Literal không tự là u32 (nó nhận kiểu từ vế kia).
bool CodeGenerator::is_unsigned(ast::Node* n) {
    if (!n) return false;
    switch (n->kind) {
        case ast::NodeKind::Identifier: {
            int r = get_var_reg(static_cast<ast::IdentifierNode*>(n)->name);
            return r >= 0 && uns_regs_.count(r) > 0;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* u = static_cast<ast::UnaryExprNode*>(n);
            if (u->op == ast::UnaryOp::Neg || u->op == ast::UnaryOp::BitNot) return is_unsigned(u->operand.get());
            return false;
        }
        case ast::NodeKind::BinaryExpr: {
            auto* b = static_cast<ast::BinaryExprNode*>(n);
            switch (b->op) {
                case ast::BinaryOp::Add: case ast::BinaryOp::Sub: case ast::BinaryOp::Mul:
                case ast::BinaryOp::Div: case ast::BinaryOp::Mod: case ast::BinaryOp::BitAnd:
                case ast::BinaryOp::BitOr: case ast::BinaryOp::BitXor:
                case ast::BinaryOp::Shl: case ast::BinaryOp::Shr:
                    return !has_i64(n) && (is_unsigned(b->left.get()) || is_unsigned(b->right.get()));
                default:
                    return false;
            }
        }
        case ast::NodeKind::FuncCall: {
            auto* c = static_cast<ast::FuncCallNode*>(n);
            auto it = func_ret_type_.find(c->name);
            return it != func_ret_type_.end() && (it->second == "origin_unsigned32" || it->second == "origin_unsigned64");
        }
        default:
            return false;
    }
}

// Có lá i64 thật (biến i64, hàm trả i64) trong biểu thức? Không tính literal và biến u64.
bool CodeGenerator::has_i64(ast::Node* n) {
    if (!n) return false;
    switch (n->kind) {
        case ast::NodeKind::Identifier: {
            int r = get_var_reg(static_cast<ast::IdentifierNode*>(n)->name);
            return r >= 0 && wide_regs_.count(r) > 0 && uns64_regs_.count(r) == 0;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* u = static_cast<ast::UnaryExprNode*>(n);
            if (u->op == ast::UnaryOp::Neg || u->op == ast::UnaryOp::BitNot) return has_i64(u->operand.get());
            return is_wide_nolit(n);
        }
        case ast::NodeKind::BinaryExpr: {
            auto* b = static_cast<ast::BinaryExprNode*>(n);
            switch (b->op) {
                case ast::BinaryOp::Add: case ast::BinaryOp::Sub: case ast::BinaryOp::Mul:
                case ast::BinaryOp::Div: case ast::BinaryOp::Mod: case ast::BinaryOp::BitAnd:
                case ast::BinaryOp::BitOr: case ast::BinaryOp::BitXor:
                case ast::BinaryOp::Shl: case ast::BinaryOp::Shr:
                    return has_i64(b->left.get()) || has_i64(b->right.get());
                default:
                    return is_wide_nolit(n);
            }
        }
        case ast::NodeKind::FuncCall: {
            auto* c = static_cast<ast::FuncCallNode*>(n);
            auto it = func_ret_type_.find(c->name);
            return it != func_ret_type_.end() && it->second == "origin_integer64";
        }
        default:
            return is_wide_nolit(n);
    }
}

// origin_unsigned64: biểu thức 64 bit không dấu (không có lá i64 thật).
bool CodeGenerator::is_u64(ast::Node* n) {
    if (!n) return false;
    switch (n->kind) {
        case ast::NodeKind::Identifier: {
            int r = get_var_reg(static_cast<ast::IdentifierNode*>(n)->name);
            return r >= 0 && uns64_regs_.count(r) > 0;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* u = static_cast<ast::UnaryExprNode*>(n);
            if (u->op == ast::UnaryOp::Neg || u->op == ast::UnaryOp::BitNot) return is_u64(u->operand.get());
            return false;
        }
        case ast::NodeKind::BinaryExpr: {
            auto* b = static_cast<ast::BinaryExprNode*>(n);
            switch (b->op) {
                case ast::BinaryOp::Add: case ast::BinaryOp::Sub: case ast::BinaryOp::Mul:
                case ast::BinaryOp::Div: case ast::BinaryOp::Mod: case ast::BinaryOp::BitAnd:
                case ast::BinaryOp::BitOr: case ast::BinaryOp::BitXor:
                case ast::BinaryOp::Shl: case ast::BinaryOp::Shr:
                    return !has_i64(n) && (is_u64(b->left.get()) || is_u64(b->right.get()));
                default:
                    return false;
            }
        }
        case ast::NodeKind::FuncCall: {
            auto* c = static_cast<ast::FuncCallNode*>(n);
            auto it = func_ret_type_.find(c->name);
            return it != func_ret_type_.end() && it->second == "origin_unsigned64";
        }
        default:
            return false;
    }
}

// Phép so sánh/số học có toán hạng u32/u64 (và không có toán hạng i64 thật sự) được sinh theo không dấu.
bool CodeGenerator::is_uns_op(ast::BinaryExprNode* b) {
    switch (b->op) {
        case ast::BinaryOp::Add: case ast::BinaryOp::Sub: case ast::BinaryOp::Mul:
        case ast::BinaryOp::Div: case ast::BinaryOp::Mod: case ast::BinaryOp::BitAnd:
        case ast::BinaryOp::BitOr: case ast::BinaryOp::BitXor:
        case ast::BinaryOp::Shl: case ast::BinaryOp::Shr:
        case ast::BinaryOp::Lt: case ast::BinaryOp::Gt: case ast::BinaryOp::Le:
        case ast::BinaryOp::Ge: case ast::BinaryOp::Eq: case ast::BinaryOp::Ne:
            break;
        default:
            return false;
    }
    if (has_i64(b->left.get()) || has_i64(b->right.get())) return false;
    return is_unsigned(b->left.get()) || is_unsigned(b->right.get());
}

// Các lệnh tiêu thụ (CMP, DIV, MOD, SHR) sinh từ một biểu thức u32 đọc giá trị theo 32 bit không dấu.
void CodeGenerator::mark_uns_consumers(size_t from, bool wide) {
    for (size_t i = from; i < instructions_.size(); i++) {
        auto op = instructions_[i].opcode;
        if (op == vm::Opcode::CMP || op == vm::Opcode::DIV || op == vm::Opcode::MOD || op == vm::Opcode::SHR) {
            instructions_[i].uns = true;
            if (wide) instructions_[i].wide = true;
        }
    }
}

bool CodeGenerator::is_wide(ast::Node* n) {
    if (!n) return false;
    switch (n->kind) {
        case ast::NodeKind::Literal: {
            auto* lit = static_cast<ast::LiteralNode*>(n);
            if (!count_lit_) return false;
            if (lit->kind != ast::LiteralKind::Int) return false;
            unsigned long long v = 0;
            try { v = std::stoull(lit->value); } catch (...) { return false; }
            return v > 2147483647ULL && v != 2147483648ULL;  // 2147483648 chỉ hợp lệ dưới dấu trừ
        }
        case ast::NodeKind::Identifier: {
            int r = get_var_reg(static_cast<ast::IdentifierNode*>(n)->name);
            return r >= 0 && wide_regs_.count(r) > 0;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* u = static_cast<ast::UnaryExprNode*>(n);
            if (u->op == ast::UnaryOp::Neg || u->op == ast::UnaryOp::BitNot ||
                u->op == ast::UnaryOp::Inc || u->op == ast::UnaryOp::Dec) {
                if (u->op == ast::UnaryOp::Neg && u->operand->kind == ast::NodeKind::Literal &&
                    static_cast<ast::LiteralNode*>(u->operand.get())->value == "2147483648") {
                    return false;  // -2147483648 là i32
                }
                return is_wide(u->operand.get());
            }
            return false;
        }
        case ast::NodeKind::BinaryExpr: {
            auto* b = static_cast<ast::BinaryExprNode*>(n);
            switch (b->op) {
                case ast::BinaryOp::Lt: case ast::BinaryOp::Gt: case ast::BinaryOp::Le:
                case ast::BinaryOp::Ge: case ast::BinaryOp::Eq: case ast::BinaryOp::Ne:
                case ast::BinaryOp::And: case ast::BinaryOp::Or:
                    return false;
                case ast::BinaryOp::Assign:
                    return is_wide(b->right.get());
                default:
                    // u32 có literal lớn (3000000000 - u) không phải i64: nhận diện trước.
                    if (count_lit_ && is_unsigned(n) && !is_u64(n)) return false;
                    return is_wide(b->left.get()) || is_wide(b->right.get());
            }
        }
        case ast::NodeKind::IndexExpr: {
            auto* ix = static_cast<ast::IndexExprNode*>(n);
            if (ix->object->kind != ast::NodeKind::Identifier) return false;
            int r = get_var_reg(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
            return r >= 0 && wide_arr_regs_.count(r) > 0;
        }
        case ast::NodeKind::FuncCall: {
            auto* c = static_cast<ast::FuncCallNode*>(n);
            auto it = func_ret_type_.find(c->name);
            return it != func_ret_type_.end() && (it->second == "origin_integer64" || it->second == "origin_unsigned64");
        }
        default:
            return false;
    }
}

int CodeGenerator::declare_var(const std::string& name) {
    if (declaring_global_) {
        if (global_next_ >= vm::VirtualMachine::kMaxGlobals) {
            throw std::runtime_error("quá nhiều biến toàn cục (tối đa " +
                                     std::to_string(vm::VirtualMachine::kMaxGlobals) + ")");
        }
        int greg = vm::VirtualMachine::kGlobalBase + global_next_++;
        wide_regs_.erase(greg);
        narrow_regs_.erase(greg);
        wide_arr_regs_.erase(greg);
        globals_by_name_[name] = greg;
        return greg;
    }
    auto& top = var_scope_stack_.back();
    auto it = top.find(name);
    if (it != top.end()) {
        return it->second;
    }
    int reg = next_reg_++;
    wide_regs_.erase(reg);
    narrow_regs_.erase(reg);
    wide_arr_regs_.erase(reg);
    if (reg >= vm::VirtualMachine::kNumRegs) {
        throw std::runtime_error("register file exhausted: too many live variables/temporaries in one frame");
    }
    reg_depth_[reg] = static_cast<int>(var_scope_stack_.size());
    // Biến sống vượt qua high-water mark → statement sau không đè lên nó.
    if (reg + 1 > var_high_water_) {
        var_high_water_ = reg + 1;
    }
    top[name] = reg;
    ref_regs_.erase(reg);
    return reg;
}

// Độ sâu phạm vi của bộ nhớ mà &operand trỏ tới; -1 nếu là bộ nhớ toàn cục (sống mãi).
int CodeGenerator::addr_depth(ast::Node* operand) {
    if (!operand) return -1;
    int cur = static_cast<int>(var_scope_stack_.size());
    auto depth_of_reg = [&](int r) {
        auto it = reg_depth_.find(r);
        return it != reg_depth_.end() ? it->second : cur;
    };
    if (operand->kind == ast::NodeKind::Identifier) {
        int r = get_local_var_reg(static_cast<ast::IdentifierNode*>(operand)->name);
        return r >= 0 ? depth_of_reg(r) : -1;
    }
    if (operand->kind == ast::NodeKind::IndexExpr) {
        auto* ix = static_cast<ast::IndexExprNode*>(operand);
        if (ix->object->kind == ast::NodeKind::Identifier) {
            int r = get_local_var_reg(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
            return r >= 0 ? depth_of_reg(r) : -1;
        }
        return cur;  // bảo thủ
    }
    return -1;
}

// Độ sâu lớn nhất của bộ nhớ cục bộ mà biểu thức n có thể mang địa chỉ; -1 nếu không.
// Bảo thủ, cùng quy tắc với backend native.
int CodeGenerator::local_addr_depth(ast::Node* n) {
    if (!n) return -1;
    switch (n->kind) {
        case ast::NodeKind::AddressOfExpr:
            return addr_depth(static_cast<ast::AddressOfExprNode*>(n)->operand.get());
        case ast::NodeKind::UnaryExpr: {
            auto* u = static_cast<ast::UnaryExprNode*>(n);
            return u->op == ast::UnaryOp::AddressOf ? addr_depth(u->operand.get()) : -1;
        }
        case ast::NodeKind::Identifier: {
            int r = get_var_reg(static_cast<ast::IdentifierNode*>(n)->name);
            auto it = r >= 0 ? stack_ptr_regs_.find(r) : stack_ptr_regs_.end();
            return it != stack_ptr_regs_.end() ? it->second : -1;
        }
        case ast::NodeKind::BinaryExpr: {
            auto* b = static_cast<ast::BinaryExprNode*>(n);
            if (b->op != ast::BinaryOp::Add) return -1;
            return std::max(local_addr_depth(b->left.get()), local_addr_depth(b->right.get()));
        }
        case ast::NodeKind::FuncCall: {
            auto* c = static_cast<ast::FuncCallNode*>(n);
            int d = -1;
            for (auto& arg : c->args) d = std::max(d, local_addr_depth(arg.get()));
            return d;
        }
        default:
            return -1;
    }
}

int CodeGenerator::get_var_reg(const std::string& name) {
    int r = lookup_var(var_scope_stack_, name);
    if (r >= 0) return r;
    auto g = globals_by_name_.find(name);
    return g != globals_by_name_.end() ? g->second : -1;
}

// Thanh ghi của biến CỤC BỘ đã khai báo (không tính toàn cục). Dùng cho khai báo:
// `let x` trong hàm không được ghi đè biến toàn cục cùng tên.
int CodeGenerator::get_local_var_reg(const std::string& name) {
    int r = get_var_reg(name);
    return r >= vm::VirtualMachine::kGlobalBase ? -1 : r;
}

void CodeGenerator::collect_class_decl(ast::GenesisDeclNode* decl) {
    if (!decl || (decl->kind != "genus" && decl->kind != "composaggregate")) return;
    class_names_.insert(decl->name);
    class_fields_[decl->name].clear();
    field_indices_[decl->name].clear();
    if (!decl->body || decl->body->kind != ast::NodeKind::Block) return;
    auto* block = static_cast<ast::BlockNode*>(decl->body.get());
    int index = 0;
    for (auto& stmt : block->statements) {
        if (stmt->kind == ast::NodeKind::VarDecl) {
            auto* field = static_cast<ast::VarDeclNode*>(stmt.get());
            std::string type = field->type.empty() ? "origin_integer32" : field->type;
            class_fields_[decl->name].push_back({field->name, type});
            field_indices_[decl->name][field->name] = index++;
        }
    }
}

void CodeGenerator::generate_function(ast::Node* node) {
    if (node->kind == ast::NodeKind::FuncDef && static_cast<ast::FuncDefNode*>(node)->is_extern) {
        return;  // extern: không sinh thân, được gọi qua VM (dlsym)
    }
    std::string name;
    std::vector<std::pair<std::string, std::string>> params;
    std::string ret_type;
    ast::Node* body = nullptr;
    if (node->kind == ast::NodeKind::FuncDef) {
        auto* func = static_cast<ast::FuncDefNode*>(node);
        name = func->name;
        params = func->params;
        ret_type = func->return_type;
        body = func->body.get();
    } else if (node->kind == ast::NodeKind::GenesisDecl) {
        auto* decl = static_cast<ast::GenesisDeclNode*>(node);
        if (decl->kind != "invoke") return;
        name = decl->name;
        params = decl->params;
        ret_type = decl->return_type;
        body = decl->body.get();
    } else {
        return;
    }

    int saved_next_reg = next_reg_;
    auto saved_scope = var_scope_stack_;
    int saved_vhw = var_high_water_;
    stack_ptr_regs_.clear();

    function_table_[name] = current_pos();

    // Mỗi hàm có frame register riêng bắt đầu ở frame_base_ (chồng lên
    // frame của caller). Global scope vẫn nhìn thấy được qua scope stack.
    push_scope();
    next_reg_ = frame_base_;
    var_high_water_ = frame_base_;
    cur_ret_wide_ = plain_type(ret_type) == "origin_integer64" || plain_type(ret_type) == "origin_unsigned64";
    cur_ret_u64_ = plain_type(ret_type) == "origin_unsigned64";
    cur_ret_narrow_ = plain_type(ret_type) == "origin_integer32";
    cur_ret_uns_ = plain_type(ret_type) == "origin_unsigned32" || plain_type(ret_type) == "origin_unsigned64";
    std::vector<int> param_regs;
    for (size_t i = 0; i < params.size(); i++) {
        int preg = declare_var(params[i].first);
        param_regs.push_back(preg);
        if (is_i64_array(plain_type(params[i].second))) wide_arr_regs_.insert(preg);
        if (plain_type(params[i].second) == "origin_integer64" || plain_type(params[i].second) == "origin_unsigned64") wide_regs_.insert(preg);
        else if (plain_type(params[i].second) == "origin_integer32") narrow_regs_.insert(preg);
        if (plain_type(params[i].second) == "origin_unsigned32" || plain_type(params[i].second) == "origin_unsigned64") uns_regs_.insert(preg); else uns_regs_.erase(preg);
        if (plain_type(params[i].second) == "origin_unsigned64") uns64_regs_.insert(preg); else uns64_regs_.erase(preg);
        if (params[i].second.compare(0, 5, "bond ") == 0) ref_regs_.insert(preg);
    }
    function_param_regs_[name] = param_regs;
    if (body) gen_stmt(body);
    emit(vm::Opcode::MOV, 0, 0, 0);
    emit(vm::Opcode::RET);
    pop_scope();

    // Frame kế tiếp bắt đầu trên frame này.
    if (next_reg_ > frame_base_) frame_base_ = next_reg_;

    next_reg_ = saved_next_reg;
    var_scope_stack_ = saved_scope;
    var_high_water_ = saved_vhw;
}

void CodeGenerator::gen_stmt(ast::Node* node) {
    switch (node->kind) {
        case ast::NodeKind::Block: {
            push_scope();
            auto* block = static_cast<ast::BlockNode*>(node);
            for (auto& stmt : block->statements) {
                // FIX register allocator: scratch register của mỗi statement
                // bắt đầu TRÊN high-water mark của các biến đang sống.
                // (Code cũ reset next_reg_ = 0 rồi restore — khiến mọi biến
                // đều được cấp register 0 và scratch đè biến.)
                next_reg_ = var_high_water_;
                gen_stmt(stmt.get());
            }
            pop_scope();
            break;
        }
        case ast::NodeKind::VarDecl: {
            auto* decl = static_cast<ast::VarDeclNode*>(node);
            int existing = get_local_var_reg(decl->name);
            int reg = (existing >= 0) ? existing : declare_var(decl->name);
            int init_depth = decl->initializer ? local_addr_depth(decl->initializer.get()) : -1;
            if (init_depth >= 0) stack_ptr_regs_[reg] = init_depth;
            else stack_ptr_regs_.erase(reg);
            std::string vt = plain_type(decl->type);
            bool decl_wide = vt == "origin_integer64" || vt == "origin_unsigned64";
            if (vt.empty() && decl->initializer) decl_wide = is_wide(decl->initializer.get());
            if (vt == "origin_integer32" && decl->initializer && is_wide(decl->initializer.get())) {
                throw std::runtime_error("không gán được kiểu origin_integer64 cho '" + decl->name + "' kiểu origin_integer32");
            }
            // origin_unsigned64 chỉ gán cho origin_unsigned64 (không tràn ngầm sang kiểu nhỏ hơn hoặc có dấu).
            if (vt != "origin_unsigned64" && !vt.empty() && decl->initializer && is_u64(decl->initializer.get())) {
                throw std::runtime_error("không gán được kiểu origin_unsigned64 cho '" + decl->name + "' kiểu " + vt);
            }
            if (decl_wide) wide_regs_.insert(reg); else wide_regs_.erase(reg);
            bool decl_uns = vt == "origin_unsigned32" || vt == "origin_unsigned64";
            if (decl_uns) uns_regs_.insert(reg); else uns_regs_.erase(reg);
            bool decl_u64 = vt == "origin_unsigned64";
            if (decl_u64) uns64_regs_.insert(reg); else uns64_regs_.erase(reg);
            bool decl_wide_arr = is_i64_array(vt);
            if (decl_wide_arr) wide_arr_regs_.insert(reg); else wide_arr_regs_.erase(reg);
            if (vt == "origin_integer32") narrow_regs_.insert(reg); else narrow_regs_.erase(reg);
            bool is_ref_decl = decl->type.compare(0, 5, "bond ") == 0;
            if (decl->initializer) {
                int init_reg;
                int src_reg = -1;
                if (decl->initializer->kind == ast::NodeKind::Identifier) {
                    src_reg = get_var_reg(static_cast<ast::IdentifierNode*>(decl->initializer.get())->name);
                }
                if (is_ref_decl && src_reg >= 0 && ref_regs_.count(src_reg)) {
                    // let ref T r2 = r;  — sao chép địa chỉ, không đọc giá trị.
                    init_reg = src_reg;
                } else {
                    bool init_ctx = decl_wide || decl_wide_arr;
                    if (init_ctx) ++wide_ctx_;
                    if (decl_uns) ++uns_ctx_;
                    if (decl_u64) ++uns64_ctx_;
                    init_reg = gen_expr(decl->initializer.get());
                    if (init_ctx) --wide_ctx_;
                    if (decl_uns) --uns_ctx_;
                    if (decl_u64) --uns64_ctx_;
                    if (vt == "origin_integer32" && is_unsigned(decl->initializer.get())) {
                        // u32 → i32: cắt về 32 bit có dấu (ADD với 0 trong ngữ cảnh i32).
                        int zr = next_reg_++;
                        instructions_.emplace_back(vm::Opcode::IMM, zr, 0, 0);
                        int tr = next_reg_++;
                        instructions_.emplace_back(vm::Opcode::ADD, tr, init_reg, zr);
                        init_reg = tr;
                    }
                }
                instructions_.emplace_back(vm::Opcode::MOV, reg, init_reg, 0);
            }
            if (is_ref_decl) {
                ref_regs_.insert(reg);
            } else {
                ref_regs_.erase(reg);
            }
            if (decl->is_dragonoid) {
                dragonoid_var_names_.push_back(decl->name);
                dragonoid_var_regs_.push_back(reg);
                instructions_.emplace_back(vm::Opcode::MARK_DRAGONOID, reg, 0, 0);
            }
            break;
        }

        case ast::NodeKind::ReturnStmt: {
            auto* ret = static_cast<ast::ReturnStmtNode*>(node);
            // Không trả về con trỏ tới bộ nhớ cục bộ (biến, phần tử mảng cục bộ, hoặc biến
            // đang giữ giá trị như vậy). Thanh ghi bị phục hồi sau RET nên con trỏ sẽ sai.
            // Cùng quy tắc với backend native; kiểm tra ở compile time.
            if (local_addr_depth(ret->value.get()) >= 0) {
                throw std::runtime_error("không được trả về con trỏ tới biến cục bộ hoặc phần tử mảng cục bộ");
            }
            if (cur_ret_narrow_ && is_wide(ret->value.get())) {
                throw std::runtime_error("không trả về giá trị origin_integer64 từ hàm kiểu origin_integer32");
            }
            if (cur_ret_wide_) ++wide_ctx_;
            if (cur_ret_uns_) ++uns_ctx_;
            if (cur_ret_u64_) ++uns64_ctx_;
            int reg = gen_expr(ret->value.get());
            if (cur_ret_wide_) --wide_ctx_;
            if (cur_ret_uns_) --uns_ctx_;
            if (cur_ret_u64_) --uns64_ctx_;
            instructions_.emplace_back(vm::Opcode::MOV, 0, reg, 0);
            instructions_.emplace_back(vm::Opcode::RET);
            break;
        }
        case ast::NodeKind::WhileStmt: {
            auto* whilestmt = static_cast<ast::WhileStmtNode*>(node);

            std::vector<int> saved_break = break_patches_;
            std::vector<int> saved_continue = continue_patches_;
            break_patches_.clear();
            continue_patches_.clear();
            ++loop_depth_;

            int loop_start = current_pos();
            int cond_jump_pos = emit_condition_jump(whilestmt->condition.get());

            push_scope();
            int body_start = current_pos();
            gen_stmt(whilestmt->body.get());
            pop_scope();

            emit_jmp(vm::Opcode::JMP, loop_start);

            int loop_exit = current_pos();
            patch(cond_jump_pos, loop_exit);
            for (int pos : break_patches_) patch(pos, loop_exit);
            for (int pos : continue_patches_) patch(pos, body_start);

            break_patches_ = saved_break;
            continue_patches_ = saved_continue;
            --loop_depth_;
            break;
        }
        case ast::NodeKind::ForStmt: {
            auto* forstmt = static_cast<ast::ForStmtNode*>(node);
            std::vector<int> saved_break = break_patches_;
            std::vector<int> saved_continue = continue_patches_;
            break_patches_.clear();
            continue_patches_.clear();
            ++loop_depth_;

            int iterator_reg = next_reg_++;
            int bound_reg = -1;
            if (forstmt->bound && forstmt->bound->kind == ast::NodeKind::FuncCall) {
                auto* call = static_cast<ast::FuncCallNode*>(forstmt->bound.get());
                if (call->name == "domain_span" && !call->args.empty()) {
                    bound_reg = gen_expr(call->args[0].get());
                }
            }
            // Iterator và bound phải sống xuyên suốt vòng lặp — nâng
            // high-water mark để body không tái dùng register của chúng.
            if (next_reg_ > var_high_water_) var_high_water_ = next_reg_;
            if (bound_reg >= 0 && bound_reg + 1 > var_high_water_) var_high_water_ = bound_reg + 1;

            push_scope();
            var_scope_stack_.back()[forstmt->iterator] = iterator_reg;

            emit(vm::Opcode::IMM, iterator_reg, 0, 0);

            int loop_start = current_pos();
            int cmp_target = (bound_reg >= 0) ? bound_reg : iterator_reg;
            emit(vm::Opcode::CMP, iterator_reg, cmp_target, 0);
            int cond_jump_pos = emit_jmp(vm::Opcode::JGE, 0);

            gen_stmt(forstmt->body.get());

            // continue phải nhảy tới bước tăng biến đếm, không phải đầu thân (sẽ lặp vô hạn).
            int continue_target = current_pos();
            int one_reg = next_reg_++;
            emit(vm::Opcode::IMM, one_reg, 1, 0);
            emit(vm::Opcode::ADD, iterator_reg, iterator_reg, one_reg);
            emit_jmp(vm::Opcode::JMP, loop_start);

            int loop_exit = current_pos();
            patch(cond_jump_pos, loop_exit);
            for (int pos : break_patches_) patch(pos, loop_exit);
            for (int pos : continue_patches_) patch(pos, continue_target);

             pop_scope();

             break_patches_ = saved_break;
             continue_patches_ = saved_continue;
             --loop_depth_;
             break;
         }
         case ast::NodeKind::SwitchStmt: {
            // REWRITE: chuỗi so sánh tuyến tính như if/elif.
            // Mỗi case: CMP cond, pattern; JNE -> case kế; <body>; JMP after_all.
            auto* sw = static_cast<ast::SwitchStmtNode*>(node);
            int cond_reg = gen_expr(sw->condition.get());
            // Giá trị điều kiện phải sống qua mọi so sánh case và các thân case: ghim nó
            // dưới high-water mark, nếu không pattern/thân case sẽ tái dùng thanh ghi này.
            int saved_vhw = var_high_water_;
            if (next_reg_ > var_high_water_) var_high_water_ = next_reg_;

            std::vector<int> check_starts;
            std::vector<int> mismatch_jumps;
            std::vector<int> exit_jumps;
            std::vector<int> saved_break = break_patches_;
            break_patches_.clear();
            ++switch_depth_;

            // recognition: gọi hàm native kiểm tra tag rồi (nếu khớp) gán giá trị vào biến.
            auto emit_native_call = [&](const std::string& fn, int arg_reg, int dst) {
                int fidx = add_string(fn);
                instructions_.emplace_back(vm::Opcode::MOV, 1, arg_reg, 0);
                instructions_.emplace_back(vm::Opcode::CALL, dst, -1 - fidx, 1);
            };
            for (auto& sw_case : sw->cases) {
                check_starts.push_back(current_pos());
                if (sw->is_recognition) {
                    if (!sw_case.is_default) {
                        int test_reg = next_reg_++;
                        emit_native_call(recognition_test_fn(sw_case.recog_ctor), cond_reg, test_reg);
                        int one_reg = next_reg_++;
                        emit(vm::Opcode::IMM, one_reg, 1, 0);
                        emit(vm::Opcode::CMP, test_reg, one_reg, 0);
                        mismatch_jumps.push_back(emit_jmp(vm::Opcode::JNE, 0));
                    } else {
                        mismatch_jumps.push_back(-1);
                    }
                    push_scope();
                    if (!sw_case.is_default && !sw_case.recog_bind.empty()) {
                        int bind_reg = declare_var(sw_case.recog_bind);
                        emit_native_call(recognition_unwrap_fn(sw_case.recog_ctor), cond_reg, bind_reg);
                    }
                    gen_stmt(sw_case.body.get());
                    pop_scope();
                    exit_jumps.push_back(emit_jmp(vm::Opcode::JMP, 0));
                    continue;
                }
                if (!sw_case.is_default) {
                    int pattern_reg = gen_expr(sw_case.pattern.get());
                    emit(vm::Opcode::CMP, cond_reg, pattern_reg, 0);
                    mismatch_jumps.push_back(emit_jmp(vm::Opcode::JNE, 0));
                } else {
                    mismatch_jumps.push_back(-1);
                }
                push_scope();
                gen_stmt(sw_case.body.get());
                pop_scope();
                exit_jumps.push_back(emit_jmp(vm::Opcode::JMP, 0));
            }

            int after_all = current_pos();
            --switch_depth_;
            for (int pos : break_patches_) patch(pos, after_all);
            break_patches_ = saved_break;
            var_high_water_ = saved_vhw;

            for (size_t i = 0; i < sw->cases.size(); ++i) {
                if (mismatch_jumps[i] >= 0) {
                    int target = (i + 1 < check_starts.size()) ? check_starts[i + 1] : after_all;
                    patch(mismatch_jumps[i], target);
                }
                patch(exit_jumps[i], after_all);
            }
            break;
        }
        case ast::NodeKind::BreakStmt: {
            if (loop_depth_ == 0 && switch_depth_ == 0) throw std::runtime_error("'break' ngoài vòng lặp");
            break_patches_.push_back(current_pos());
            emit_jmp(vm::Opcode::JMP, 0);
            break;
        }
        case ast::NodeKind::ContinueStmt: {
            if (loop_depth_ == 0) throw std::runtime_error("'continue' ngoài vòng lặp");
            continue_patches_.push_back(current_pos());
            emit_jmp(vm::Opcode::JMP, 0);
            break;
        }
        case ast::NodeKind::ExprStmt: {
            auto* expr = static_cast<ast::ExprStmtNode*>(node);
            gen_expr(expr->expression.get());
            break;
        }
        case ast::NodeKind::BinaryExpr:
            gen_expr(node);
            break;
        case ast::NodeKind::FuncDef:
            generate_function(node);
            break;
        case ast::NodeKind::GenesisDecl: {
            auto* decl = static_cast<ast::GenesisDeclNode*>(node);
            if (decl->kind == "invoke") {
                generate_function(decl);
            } else if (decl->kind == "vessel_of_creation") {
                int existing = get_local_var_reg(decl->name);
                int reg = (existing >= 0) ? existing : declare_var(decl->name);
                if (decl->body) {
                    int init_reg = gen_expr(decl->body.get());
                    instructions_.emplace_back(vm::Opcode::MOV, reg, init_reg, 0);
                }
            } else if (decl->kind == "genus" || decl->kind == "composaggregate") {
                collect_class_decl(decl);
                if (decl->body && decl->body->kind == ast::NodeKind::Block) {
                    auto* block = static_cast<ast::BlockNode*>(decl->body.get());
                    for (auto& stmt : block->statements) {
                        if (stmt->kind == ast::NodeKind::FuncDef ||
                            (stmt->kind == ast::NodeKind::GenesisDecl && static_cast<ast::GenesisDeclNode*>(stmt.get())->kind == "invoke")) {
                            std::string method_name = stmt->kind == ast::NodeKind::FuncDef
                                ? static_cast<ast::FuncDefNode*>(stmt.get())->name
                                : static_cast<ast::GenesisDeclNode*>(stmt.get())->name;
                            generate_function(stmt.get());
                            function_table_[method_key(decl->name, method_name)] = function_table_[method_name];
                            // FIX: alias cả param regs — call-site tra cứu theo
                            // method_key("Class", "method") để MOV receiver vào
                            // param[0] của callee (trước đây chỉ alias function_table_).
                            function_param_regs_[method_key(decl->name, method_name)] = function_param_regs_[method_name];
                        }
                    }
                }
            }
            break;
        }
        case ast::NodeKind::IncorporateStmt: {
            std::vector<ast::IncorporateItem> items;
            auto* inc = static_cast<ast::IncorporateNode*>(node);
            items = inc->items;
            for (const auto& item : items) {
                const std::string& module = item.module;
                incorporate_module(module);
                module::ModuleLoader::instance().load_module(module);
                const auto* mod_ast = module::ModuleLoader::instance().get_module_ast(module);
                if (!mod_ast) continue;

                std::vector<std::string> allowed_symbols;
                if (item.mode == ast::IncorporateMode::Selective) {
                    allowed_symbols = item.symbols;
                    const auto& exports = module::ModuleLoader::instance().get_functions(module);
                    for (const auto& sym : allowed_symbols) {
                        bool found = false;
                        for (const auto& sig : exports) {
                            if (sig.name == sym) { found = true; break; }
                        }
                        if (!found) {
                            std::string only_list;
                            for (const auto& s : allowed_symbols) {
                                if (!only_list.empty()) only_list += ", ";
                                only_list += s;
                            }
                            throw std::runtime_error("Incorporate '" + module + " only " + only_list + "': symbol '" + sym + "' is not exported by module '" + module + "'");
                        }
                    }
                    incorporated_selective_[module] = allowed_symbols;
                } else {
                    incorporated_selective_.erase(module);
                }

                for (auto& stmt : mod_ast->statements) {
                    if (stmt->kind == ast::NodeKind::GenesisDecl) {
                        auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
                        if (decl->kind == "invoke") {
                            std::string original_name = decl->name;
                            decl->name = module + "<->" + original_name;
                            if (item.mode == ast::IncorporateMode::Selective) {
                                bool sel = false;
                                for (const auto& s : allowed_symbols) if (s == original_name) { sel = true; break; }
                                if (!sel) { decl->name = original_name; continue; }
                            }
                            generate_function(decl);
                            decl->name = original_name;
                        }
                    } else if (stmt->kind == ast::NodeKind::NamespaceDecl) {
                        auto* ns = static_cast<ast::NamespaceDeclNode*>(stmt.get());
                        for (auto& child : ns->body) {
                            if (child->kind == ast::NodeKind::FuncDef) {
                                auto* func = static_cast<ast::FuncDefNode*>(child.get());
                                if (!func->is_exported) continue;
                                if (item.mode == ast::IncorporateMode::Selective) {
                                    bool sel = false;
                                    for (const auto& s : allowed_symbols) if (s == func->name) { sel = true; break; }
                                    if (!sel) continue;
                                }
                                std::string original_name = func->name;
                                func->name = module + "<->" + func->name;
                                generate_function(func);
                                func->name = original_name;
                            }
                        }
                    }
                }
            }
            break;
        }
        case ast::NodeKind::InitializeHeavenStmt: {
            instructions_.emplace_back(vm::Opcode::INIT_HEAVEN, 0, 0, 0);
            break;
        }
        case ast::NodeKind::IfStmt: {
            auto* ifstmt = static_cast<ast::IfStmtNode*>(node);
            int if_cond_jump = emit_condition_jump(ifstmt->condition.get());

            push_scope();
            int if_body_start = current_pos();
            gen_stmt(ifstmt->then_block.get());
            pop_scope();
            int if_exit_jump = emit_jmp(vm::Opcode::JMP, 0);

            // FIX elif: lưu riêng ĐIỂM VÀO đoạn điều kiện (vị trí CMP) và
            // VỊ TRÍ cái jump-if-false. Code cũ dùng chung một vị trí (cái
            // jump) làm cả hai — khiến if-false nhảy tới JLT của elif mà
            // không chạy CMP mới, cmp_result_ cũ khiến elif bị đánh giá sai.
            std::vector<int> elif_starts;
            std::vector<int> elif_false_jumps;
            std::vector<int> elif_exit_jumps;
            for (auto& [cond, body] : ifstmt->elif_chain) {
                int start = current_pos();
                int false_jump = emit_condition_jump(cond.get());
                elif_starts.push_back(start);
                elif_false_jumps.push_back(false_jump);
                push_scope();
                gen_stmt(body.get());
                pop_scope();
                elif_exit_jumps.push_back(emit_jmp(vm::Opcode::JMP, 0));
            }

            int else_body_start = -1;
            if (ifstmt->else_block) {
                else_body_start = current_pos();
                push_scope();
                gen_stmt(ifstmt->else_block.get());
                pop_scope();
            }

            int after_all = current_pos();

            patch(if_cond_jump, !elif_starts.empty() ? elif_starts[0] : (else_body_start >= 0 ? else_body_start : after_all));
            for (size_t i = 0; i < elif_false_jumps.size(); ++i) {
                int target = (i + 1 < elif_starts.size()) ? elif_starts[i + 1] : (else_body_start >= 0 ? else_body_start : after_all);
                patch(elif_false_jumps[i], target);
            }
            patch(if_exit_jump, after_all);
            for (int j : elif_exit_jumps) patch(j, after_all);
            break;
        }
        default:
            break;
    }
}

// Giá trị con trỏ của toán hạng của `*`. Với biến `ref`, lấy chỉ số đã lưu
// (không auto-deref), vì `*r` phải đi qua địa chỉ mà r giữ.
int CodeGenerator::gen_pointer_value(ast::Node* node) {
    if (node->kind == ast::NodeKind::Identifier) {
        int var_reg = get_var_reg(static_cast<ast::IdentifierNode*>(node)->name);
        if (var_reg >= 0 && ref_regs_.count(var_reg)) {
            int reg = next_reg_++;
            instructions_.emplace_back(vm::Opcode::MOV, reg, var_reg, 0);
            return reg;
        }
    }
    return gen_expr(node);
}

int CodeGenerator::gen_lvalue_address(ast::Node* node) {
    if (!node) throw std::runtime_error("Invalid address-of target");
    if (node->kind == ast::NodeKind::Identifier) {
        auto* id = static_cast<ast::IdentifierNode*>(node);
        int reg = get_var_reg(id->name);
        if (reg < 0) reg = declare_var(id->name);
        return reg;
    }
    if (node->kind == ast::NodeKind::MemberExpr) {
        auto* member = static_cast<ast::MemberExprNode*>(node);
        return gen_expr(member->object.get());
    }
    if (node->kind == ast::NodeKind::UnaryExpr) {
        auto* unary = static_cast<ast::UnaryExprNode*>(node);
        if (unary->op == ast::UnaryOp::Deref) {
            return gen_pointer_value(unary->operand.get());
        }
    }
    throw std::runtime_error("Invalid address-of target");
}

int CodeGenerator::gen_expr(ast::Node* node) {
    switch (node->kind) {
        case ast::NodeKind::Literal: {
            auto* lit = static_cast<ast::LiteralNode*>(node);
            int reg = next_reg_++;
            if (lit->kind == ast::LiteralKind::Int) {
                // Literal i32: 2147483648 chỉ hợp lệ ngay dưới dấu trừ (INT_MIN), như backend native.
                unsigned long long uv = 0;
                try { uv = std::stoull(lit->value); } catch (...) {
                    throw std::runtime_error("literal '" + lit->value + "' vượt quá dải origin_unsigned64");
                }
                if (uv > 9223372036854775807ULL && uns64_ctx_ == 0) {
                    throw std::runtime_error("literal '" + lit->value + "' vượt quá dải origin_integer64");
                }
                long long v = static_cast<long long>(uv);
                if (v > 2147483648LL && wide_ctx_ == 0 && uns_ctx_ == 0) {
                    throw std::runtime_error("literal '" + lit->value + "' vượt quá dải origin_integer32");
                }
                if (v > 4294967295LL && wide_ctx_ == 0) {
                    throw std::runtime_error("literal '" + lit->value + "' vượt quá dải origin_unsigned32");
                }
                if ((v > 2147483647LL || v < 0) && (v != 2147483648LL || wide_ctx_ > 0 || uns_ctx_ > 0)) {
                    // Hằng 64 bit: nửa cao (có dấu) và nửa thấp (32 bit không dấu).
                    instructions_.emplace_back(vm::Opcode::IMM64, reg, static_cast<int>(v >> 32),
                                               static_cast<int>(static_cast<unsigned int>(v & 0xFFFFFFFFLL)));
                } else {
                    instructions_.emplace_back(vm::Opcode::IMM, reg, static_cast<int>(static_cast<unsigned int>(v)), 0);
                }
            } else if (lit->kind == ast::LiteralKind::Bool) {
                instructions_.emplace_back(vm::Opcode::IMM, reg, lit->value == "veracious" ? 1 : 0, 0);
            } else if (lit->kind == ast::LiteralKind::String) {
                int str_idx = add_string(lit->value);
                instructions_.emplace_back(vm::Opcode::SIMM, reg, str_idx, 0);
            } else if (lit->kind == ast::LiteralKind::Float) {
                instructions_.emplace_back(vm::Opcode::IMM, reg, (int)std::stof(lit->value), 0);
            } else if (lit->kind == ast::LiteralKind::Char) {
                instructions_.emplace_back(vm::Opcode::IMM, reg, static_cast<int>(decode_char_literal(lit->value)), 0);
            }
            return reg;
        }
        case ast::NodeKind::BinaryExpr: {
            auto* bin = static_cast<ast::BinaryExprNode*>(node);
            if (bin->op == ast::BinaryOp::Assign) {
                int dst_reg = bin->left->kind == ast::NodeKind::Identifier
                                  ? get_var_reg(static_cast<ast::IdentifierNode*>(bin->left.get())->name) : -1;
                if (bin->left->kind == ast::NodeKind::IndexExpr && is_wide(bin->left.get())) {
                    dst_reg = -2;  // phần tử i64: ngữ cảnh i64 cho vế phải (không kiểm tra kiểu biến)
                }
                if (dst_reg >= 0 && narrow_regs_.count(dst_reg) && is_wide(bin->right.get())) {
                    throw std::runtime_error("không gán được kiểu origin_integer64 cho biến origin_integer32");
                }
                if (dst_reg >= 0 && !uns64_regs_.count(dst_reg) && is_u64(bin->right.get())) {
                    throw std::runtime_error("không gán được kiểu origin_unsigned64 cho biến không phải origin_unsigned64");
                }
                bool dst_wide = (dst_reg >= 0 && wide_regs_.count(dst_reg) > 0) || dst_reg == -2;
                bool dst_uns = dst_reg >= 0 && uns_regs_.count(dst_reg) > 0;
                bool dst_u64 = dst_reg >= 0 && uns64_regs_.count(dst_reg) > 0;
                if (dst_wide) ++wide_ctx_;
                if (dst_uns) ++uns_ctx_;
                if (dst_u64) ++uns64_ctx_;
                int right_reg = gen_expr(bin->right.get());
                if (dst_wide) --wide_ctx_;
                if (dst_uns) --uns_ctx_;
                if (dst_u64) --uns64_ctx_;
                if (dst_reg >= 0 && narrow_regs_.count(dst_reg) && is_unsigned(bin->right.get())) {
                    // u32 → i32: cắt về 32 bit có dấu.
                    int zr = next_reg_++;
                    instructions_.emplace_back(vm::Opcode::IMM, zr, 0, 0);
                    int tr = next_reg_++;
                    instructions_.emplace_back(vm::Opcode::ADD, tr, right_reg, zr);
                    right_reg = tr;
                }
                if (bin->left->kind == ast::NodeKind::Identifier) {
                    auto* left = static_cast<ast::IdentifierNode*>(bin->left.get());
                    int left_reg = get_var_reg(left->name);
                    if (left_reg < 0) left_reg = declare_var(left->name);
                    int d = local_addr_depth(bin->right.get());
                    if (d >= 0) {
                        // Con trỏ tới bộ nhớ của phạm vi trong không được sống lâu hơn bộ nhớ đó.
                        int dest = left_reg >= vm::VirtualMachine::kGlobalBase ? 0
                                 : (reg_depth_.count(left_reg) ? reg_depth_[left_reg] : 0);
                        if (d > dest) {
                            throw std::runtime_error("con trỏ tới biến hoặc mảng của phạm vi trong không được gán ra biến '" +
                                                     left->name + "' ở phạm vi ngoài");
                        }
                        int prev = stack_ptr_regs_.count(left_reg) ? stack_ptr_regs_[left_reg] : -1;
                        stack_ptr_regs_[left_reg] = std::max(d, prev);
                    }
                    instructions_.emplace_back(vm::Opcode::MOV, left_reg, right_reg, 0);
                    return right_reg;
                }
                if (bin->left->kind == ast::NodeKind::IndexExpr) {
                    auto* idx = static_cast<ast::IndexExprNode*>(bin->left.get());
                    int obj_reg = gen_expr(idx->object.get());
                    int index_reg = gen_expr(idx->index.get());
                    emit(vm::Opcode::ARR_SET, obj_reg, index_reg, right_reg);
                    return right_reg;
                }
                if (bin->left->kind == ast::NodeKind::MemberExpr) {
                    auto* member = static_cast<ast::MemberExprNode*>(bin->left.get());
                    int obj_reg = gen_expr(member->object.get());
                    if (member->field_index < 0) throw std::runtime_error("Unknown field index for '" + member->field + "'");
                    instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, right_reg);
                    return right_reg;
                }
                if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                    auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                    if (unary->op != ast::UnaryOp::Deref) throw std::runtime_error("Invalid assignment target");
                    int ptr_reg = gen_pointer_value(unary->operand.get());
                    instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, right_reg, 0);
                    return right_reg;
                }
                throw std::runtime_error("Invalid assignment target");
            }
            // u32 (không có i64 thật sự): toán hạng vào ngữ cảnh u32; literal trong đó tới 2^32-1.
            bool uns_op = is_uns_op(bin);
            bool is_cmp_bin = bin->op == ast::BinaryOp::Lt || bin->op == ast::BinaryOp::Gt ||
                              bin->op == ast::BinaryOp::Le || bin->op == ast::BinaryOp::Ge ||
                              bin->op == ast::BinaryOp::Eq || bin->op == ast::BinaryOp::Ne;
            bool u64_op = uns_op && (is_cmp_bin ? (is_u64(bin->left.get()) || is_u64(bin->right.get())) : is_u64(node));
            bool wide_bin = uns_op ? u64_op : is_wide(node);
            // Toán hạng vào ngữ cảnh i64 nếu một bên là i64 (kể cả so sánh: `a == 3000000000`).
            bool wide_ops = uns_op ? u64_op : (wide_bin || is_wide(bin->left.get()) || is_wide(bin->right.get()));
            if (wide_ops) ++wide_ctx_;
            if (uns_op) ++uns_ctx_;
            if (u64_op) ++uns64_ctx_;
            int left_reg = gen_expr(bin->left.get());
            int right_reg = gen_expr(bin->right.get());
            if (wide_ops) --wide_ctx_;
            if (uns_op) --uns_ctx_;
            if (u64_op) --uns64_ctx_;
            // Khi thoát khối (mọi return bên dưới), đánh dấu các lệnh tiêu thụ sinh ra là u32/u64.
            struct UnsMarkGuard {
                CodeGenerator* g; size_t from; bool on; bool u64;
                ~UnsMarkGuard() { if (on) g->mark_uns_consumers(from, u64); }
            } uns_guard{this, instructions_.size(), uns_op, u64_op};
            int result_reg = next_reg_++;
            switch (bin->op) {
                case ast::BinaryOp::Add:
                    instructions_.emplace_back(vm::Opcode::ADD, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::Sub:
                    instructions_.emplace_back(vm::Opcode::SUB, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::Mul:
                    instructions_.emplace_back(vm::Opcode::MUL, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::Div:
                    instructions_.emplace_back(vm::Opcode::DIV, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::Mod:
                    instructions_.emplace_back(vm::Opcode::MOD, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::BitAnd:
                    instructions_.emplace_back(vm::Opcode::BITAND, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::BitOr:
                    instructions_.emplace_back(vm::Opcode::BITOR, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::BitXor:
                    instructions_.emplace_back(vm::Opcode::BITXOR, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::Shl:
                    instructions_.emplace_back(vm::Opcode::SHL, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::Shr:
                    instructions_.emplace_back(vm::Opcode::SHR, result_reg, left_reg, right_reg);
                    if (wide_bin) instructions_.back().wide = true;
                    break;
                case ast::BinaryOp::AddAssign: {
                    if (bin->left->kind == ast::NodeKind::Identifier) {
                        auto* left = static_cast<ast::IdentifierNode*>(bin->left.get());
                        int var_reg = get_var_reg(left->name);
                        if (narrow_regs_.count(var_reg) && is_wide(bin->right.get())) {
                            throw std::runtime_error("không gán được kiểu origin_integer64 cho biến origin_integer32");
                        }
                        bool wide_c = wide_regs_.count(var_reg) > 0 || is_wide(bin->right.get());
                        if (wide_c) ++wide_ctx_;
                        int right_reg = gen_expr(bin->right.get());
                        if (wide_c) --wide_ctx_;
                        instructions_.emplace_back(vm::Opcode::ADD, var_reg, var_reg, right_reg);
                        if (wide_c) instructions_.back().wide = true;
                        return var_reg;
                    }
                    int ix_obj = -1, ix_idx = -1;
                    int left_reg = gen_compound_read(bin->left.get(), ix_obj, ix_idx);
                    int right_reg = gen_expr(bin->right.get());
                    instructions_.emplace_back(vm::Opcode::ADD, left_reg, left_reg, right_reg);
                    if (bin->left->kind == ast::NodeKind::MemberExpr) {
                        auto* member = static_cast<ast::MemberExprNode*>(bin->left.get());
                        int obj_reg = gen_expr(member->object.get());
                        instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::IndexExpr) {
                        instructions_.emplace_back(vm::Opcode::ARR_SET, ix_obj, ix_idx, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                        auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                        if (unary->op == ast::UnaryOp::Deref) {
                            int ptr_reg = gen_pointer_value(unary->operand.get());
                            instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, left_reg, 0);
                        }
                    }
                    return left_reg;
                }
                case ast::BinaryOp::SubAssign: {
                    if (bin->left->kind == ast::NodeKind::Identifier) {
                        auto* left = static_cast<ast::IdentifierNode*>(bin->left.get());
                        int var_reg = get_var_reg(left->name);
                        if (narrow_regs_.count(var_reg) && is_wide(bin->right.get())) {
                            throw std::runtime_error("không gán được kiểu origin_integer64 cho biến origin_integer32");
                        }
                        bool wide_c = wide_regs_.count(var_reg) > 0 || is_wide(bin->right.get());
                        if (wide_c) ++wide_ctx_;
                        int right_reg = gen_expr(bin->right.get());
                        if (wide_c) --wide_ctx_;
                        instructions_.emplace_back(vm::Opcode::SUB, var_reg, var_reg, right_reg);
                        if (wide_c) instructions_.back().wide = true;
                        return var_reg;
                    }
                    int ix_obj = -1, ix_idx = -1;
                    int left_reg = gen_compound_read(bin->left.get(), ix_obj, ix_idx);
                    int right_reg = gen_expr(bin->right.get());
                    instructions_.emplace_back(vm::Opcode::SUB, left_reg, left_reg, right_reg);
                    if (bin->left->kind == ast::NodeKind::MemberExpr) {
                        auto* member = static_cast<ast::MemberExprNode*>(bin->left.get());
                        int obj_reg = gen_expr(member->object.get());
                        instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::IndexExpr) {
                        instructions_.emplace_back(vm::Opcode::ARR_SET, ix_obj, ix_idx, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                        auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                        if (unary->op == ast::UnaryOp::Deref) {
                            int ptr_reg = gen_pointer_value(unary->operand.get());
                            instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, left_reg, 0);
                        }
                    }
                    return left_reg;
                }
                case ast::BinaryOp::MulAssign: {
                    if (bin->left->kind == ast::NodeKind::Identifier) {
                        auto* left = static_cast<ast::IdentifierNode*>(bin->left.get());
                        int var_reg = get_var_reg(left->name);
                        if (narrow_regs_.count(var_reg) && is_wide(bin->right.get())) {
                            throw std::runtime_error("không gán được kiểu origin_integer64 cho biến origin_integer32");
                        }
                        bool wide_c = wide_regs_.count(var_reg) > 0 || is_wide(bin->right.get());
                        if (wide_c) ++wide_ctx_;
                        int right_reg = gen_expr(bin->right.get());
                        if (wide_c) --wide_ctx_;
                        instructions_.emplace_back(vm::Opcode::MUL, var_reg, var_reg, right_reg);
                        if (wide_c) instructions_.back().wide = true;
                        return var_reg;
                    }
                    int ix_obj = -1, ix_idx = -1;
                    int left_reg = gen_compound_read(bin->left.get(), ix_obj, ix_idx);
                    int right_reg = gen_expr(bin->right.get());
                    instructions_.emplace_back(vm::Opcode::MUL, left_reg, left_reg, right_reg);
                    if (bin->left->kind == ast::NodeKind::MemberExpr) {
                        auto* member = static_cast<ast::MemberExprNode*>(bin->left.get());
                        int obj_reg = gen_expr(member->object.get());
                        instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::IndexExpr) {
                        instructions_.emplace_back(vm::Opcode::ARR_SET, ix_obj, ix_idx, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                        auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                        if (unary->op == ast::UnaryOp::Deref) {
                            int ptr_reg = gen_pointer_value(unary->operand.get());
                            instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, left_reg, 0);
                        }
                    }
                    return left_reg;
                }
                case ast::BinaryOp::DivAssign: {
                    if (bin->left->kind == ast::NodeKind::Identifier) {
                        auto* left = static_cast<ast::IdentifierNode*>(bin->left.get());
                        int var_reg = get_var_reg(left->name);
                        if (narrow_regs_.count(var_reg) && is_wide(bin->right.get())) {
                            throw std::runtime_error("không gán được kiểu origin_integer64 cho biến origin_integer32");
                        }
                        bool wide_c = wide_regs_.count(var_reg) > 0 || is_wide(bin->right.get());
                        if (wide_c) ++wide_ctx_;
                        int right_reg = gen_expr(bin->right.get());
                        if (wide_c) --wide_ctx_;
                        instructions_.emplace_back(vm::Opcode::DIV, var_reg, var_reg, right_reg);
                        if (wide_c) instructions_.back().wide = true;
                        return var_reg;
                    }
                    int ix_obj = -1, ix_idx = -1;
                    int left_reg = gen_compound_read(bin->left.get(), ix_obj, ix_idx);
                    int right_reg = gen_expr(bin->right.get());
                    instructions_.emplace_back(vm::Opcode::DIV, left_reg, left_reg, right_reg);
                    if (bin->left->kind == ast::NodeKind::MemberExpr) {
                        auto* member = static_cast<ast::MemberExprNode*>(bin->left.get());
                        int obj_reg = gen_expr(member->object.get());
                        instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::IndexExpr) {
                        instructions_.emplace_back(vm::Opcode::ARR_SET, ix_obj, ix_idx, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                        auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                        if (unary->op == ast::UnaryOp::Deref) {
                            int ptr_reg = gen_pointer_value(unary->operand.get());
                            instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, left_reg, 0);
                        }
                    }
                    return left_reg;
                }
                case ast::BinaryOp::ModAssign: {
                    if (bin->left->kind == ast::NodeKind::Identifier) {
                        auto* left = static_cast<ast::IdentifierNode*>(bin->left.get());
                        int var_reg = get_var_reg(left->name);
                        if (narrow_regs_.count(var_reg) && is_wide(bin->right.get())) {
                            throw std::runtime_error("không gán được kiểu origin_integer64 cho biến origin_integer32");
                        }
                        bool wide_c = wide_regs_.count(var_reg) > 0 || is_wide(bin->right.get());
                        if (wide_c) ++wide_ctx_;
                        int right_reg = gen_expr(bin->right.get());
                        if (wide_c) --wide_ctx_;
                        instructions_.emplace_back(vm::Opcode::MOD, var_reg, var_reg, right_reg);
                        if (wide_c) instructions_.back().wide = true;
                        return var_reg;
                    }
                    int ix_obj = -1, ix_idx = -1;
                    int left_reg = gen_compound_read(bin->left.get(), ix_obj, ix_idx);
                    int right_reg = gen_expr(bin->right.get());
                    instructions_.emplace_back(vm::Opcode::MOD, left_reg, left_reg, right_reg);
                    if (bin->left->kind == ast::NodeKind::MemberExpr) {
                        auto* member = static_cast<ast::MemberExprNode*>(bin->left.get());
                        int obj_reg = gen_expr(member->object.get());
                        instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::IndexExpr) {
                        instructions_.emplace_back(vm::Opcode::ARR_SET, ix_obj, ix_idx, left_reg);
                    } else if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                        auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                        if (unary->op == ast::UnaryOp::Deref) {
                            int ptr_reg = gen_pointer_value(unary->operand.get());
                            instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, left_reg, 0);
                        }
                    }
                    return left_reg;
                }
                // FIX: so sánh khi là GIÁ TRỊ (print, or/and, gán...) —
                // trước đây không có case nào nên trả register rác.
                case ast::BinaryOp::Lt: {
                    emit(vm::Opcode::CMP, left_reg, right_reg, 0);
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int jpos = emit(vm::Opcode::JGE, 0, 0, 0);
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    patch(jpos, current_pos());
                    break;
                }
                case ast::BinaryOp::Gt: {
                    emit(vm::Opcode::CMP, left_reg, right_reg, 0);
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int jpos = emit(vm::Opcode::JLE, 0, 0, 0);
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    patch(jpos, current_pos());
                    break;
                }
                case ast::BinaryOp::Le: {
                    emit(vm::Opcode::CMP, left_reg, right_reg, 0);
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int jpos = emit(vm::Opcode::JGT, 0, 0, 0);
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    patch(jpos, current_pos());
                    break;
                }
                case ast::BinaryOp::Ge: {
                    emit(vm::Opcode::CMP, left_reg, right_reg, 0);
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int jpos = emit(vm::Opcode::JLT, 0, 0, 0);
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    patch(jpos, current_pos());
                    break;
                }
                case ast::BinaryOp::Eq: {
                    emit(vm::Opcode::CMP, left_reg, right_reg, 0);
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int jpos = emit(vm::Opcode::JNE, 0, 0, 0);
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    patch(jpos, current_pos());
                    break;
                }
                case ast::BinaryOp::Ne: {
                    emit(vm::Opcode::CMP, left_reg, right_reg, 0);
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int jpos = emit(vm::Opcode::JEQ, 0, 0, 0);
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    patch(jpos, current_pos());
                    break;
                }
                case ast::BinaryOp::And: {
                    int zero_reg = next_reg_++;
                    emit(vm::Opcode::IMM, zero_reg, 0, 0);
                    emit(vm::Opcode::CMP, left_reg, zero_reg, 0);
                    int left_zero_jump = emit_jmp(vm::Opcode::JEQ, 0);
                    emit(vm::Opcode::CMP, right_reg, zero_reg, 0);
                    int right_zero_jump = emit_jmp(vm::Opcode::JEQ, 0);
                    int true_pos = current_pos();
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    int end_jump = emit_jmp(vm::Opcode::JMP, 0);
                    int zero_pos = current_pos();
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int end_pos = current_pos();
                    patch(left_zero_jump, zero_pos);
                    patch(right_zero_jump, zero_pos);
                    patch(end_jump, end_pos);
                    break;
                }
                case ast::BinaryOp::Or: {
                    int zero_reg = next_reg_++;
                    emit(vm::Opcode::IMM, zero_reg, 0, 0);
                    emit(vm::Opcode::CMP, left_reg, zero_reg, 0);
                    int left_true_jump = emit_jmp(vm::Opcode::JNE, 0);
                    emit(vm::Opcode::CMP, right_reg, zero_reg, 0);
                    int right_true_jump = emit_jmp(vm::Opcode::JNE, 0);
                    int false_pos = current_pos();
                    emit(vm::Opcode::IMM, result_reg, 0, 0);
                    int end_jump = emit_jmp(vm::Opcode::JMP, 0);
                    int true_pos = current_pos();
                    emit(vm::Opcode::IMM, result_reg, 1, 0);
                    int end_pos = current_pos();
                    patch(left_true_jump, true_pos);
                    patch(right_true_jump, true_pos);
                    patch(end_jump, end_pos);
                    (void)false_pos;
                    break;
                }
                default:
                    break;
            }
            return result_reg;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* unary = static_cast<ast::UnaryExprNode*>(node);
            if (unary->op == ast::UnaryOp::AddressOf && unary->operand->kind == ast::NodeKind::IndexExpr) {
                // &a[i]: con trỏ phần tử (ELEMPTR kiểm tra biên ngay lúc lấy địa chỉ).
                auto* ix = static_cast<ast::IndexExprNode*>(unary->operand.get());
                int arr_reg = gen_expr(ix->object.get());
                int idx_reg = gen_expr(ix->index.get());
                int r = next_reg_++;
                emit(vm::Opcode::ELEMPTR, r, arr_reg, idx_reg);
                return r;
            }
            if (unary->op == ast::UnaryOp::AddressOf) {
                // &x: con trỏ thanh ghi có tag (REFREG), LOAD/STORE đi qua chỉ số thanh ghi này.
                int addr = gen_lvalue_address(unary->operand.get());
                int r = next_reg_++;
                emit(vm::Opcode::REFREG, r, addr, 0);
                return r;
            }
            if (unary->op == ast::UnaryOp::Deref) {
                int ptr_reg = gen_pointer_value(unary->operand.get());
                int result_reg = next_reg_++;
                instructions_.emplace_back(vm::Opcode::LOAD, ptr_reg, result_reg, 0);
                return result_reg;
            }
            if (unary->op == ast::UnaryOp::Inc) {
                int result_reg = gen_expr(unary->operand.get());
                int one_reg = next_reg_++;
                emit(vm::Opcode::IMM, one_reg, 1, 0);
                emit(vm::Opcode::ADD, result_reg, result_reg, one_reg);
                if (is_wide(unary->operand.get())) instructions_.back().wide = true;
                if (unary->operand->kind == ast::NodeKind::Identifier) {
                    auto* id = static_cast<ast::IdentifierNode*>(unary->operand.get());
                    int var_reg = get_var_reg(id->name);
                    instructions_.emplace_back(vm::Opcode::MOV, var_reg, result_reg, 0);
                } else if (unary->operand->kind == ast::NodeKind::MemberExpr) {
                    auto* member = static_cast<ast::MemberExprNode*>(unary->operand.get());
                    int obj_reg = gen_expr(member->object.get());
                    instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, result_reg);
                } else if (unary->operand->kind == ast::NodeKind::UnaryExpr) {
                    auto* inner = static_cast<ast::UnaryExprNode*>(unary->operand.get());
                    if (inner->op == ast::UnaryOp::Deref) {
                        int ptr_reg = gen_pointer_value(inner->operand.get());
                        instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, result_reg, 0);
                    }
                }
                return result_reg;
            }
            if (unary->op == ast::UnaryOp::Dec) {
                int result_reg = gen_expr(unary->operand.get());
                int one_reg = next_reg_++;
                emit(vm::Opcode::IMM, one_reg, 1, 0);
                emit(vm::Opcode::SUB, result_reg, result_reg, one_reg);
                if (is_wide(unary->operand.get())) instructions_.back().wide = true;
                if (unary->operand->kind == ast::NodeKind::Identifier) {
                    auto* id = static_cast<ast::IdentifierNode*>(unary->operand.get());
                    int var_reg = get_var_reg(id->name);
                    instructions_.emplace_back(vm::Opcode::MOV, var_reg, result_reg, 0);
                } else if (unary->operand->kind == ast::NodeKind::MemberExpr) {
                    auto* member = static_cast<ast::MemberExprNode*>(unary->operand.get());
                    int obj_reg = gen_expr(member->object.get());
                    instructions_.emplace_back(vm::Opcode::SETFIELD, obj_reg, member->field_index, result_reg);
                } else if (unary->operand->kind == ast::NodeKind::UnaryExpr) {
                    auto* inner = static_cast<ast::UnaryExprNode*>(unary->operand.get());
                    if (inner->op == ast::UnaryOp::Deref) {
                        int ptr_reg = gen_pointer_value(inner->operand.get());
                        instructions_.emplace_back(vm::Opcode::STORE, ptr_reg, result_reg, 0);
                    }
                }
                return result_reg;
            }
            int operand_reg = gen_expr(unary->operand.get());
            int result_reg = next_reg_++;
            if (unary->op == ast::UnaryOp::Neg) {
                int zero_reg = next_reg_++;
                emit(vm::Opcode::IMM, zero_reg, 0, 0);
                emit(vm::Opcode::SUB, result_reg, zero_reg, operand_reg);
                if (is_wide(unary->operand.get())) instructions_.back().wide = true;
            } else if (unary->op == ast::UnaryOp::BitNot) {
                int zero_reg = next_reg_++;
                emit(vm::Opcode::IMM, zero_reg, 0, 0);
                emit(vm::Opcode::SUB, result_reg, zero_reg, operand_reg);
                if (is_wide(unary->operand.get())) instructions_.back().wide = true;
                int one_reg = next_reg_++;
                emit(vm::Opcode::IMM, one_reg, 1, 0);
                emit(vm::Opcode::SUB, result_reg, result_reg, one_reg);
                if (is_wide(unary->operand.get())) instructions_.back().wide = true;
            } else {
                int zero_reg = next_reg_++;
                emit(vm::Opcode::IMM, zero_reg, 0, 0);
                emit(vm::Opcode::CMP, operand_reg, zero_reg, 0);
                int nonzero_jump = emit_jmp(vm::Opcode::JNE, 0);
                emit(vm::Opcode::IMM, result_reg, 1, 0);
                int end_jump = emit_jmp(vm::Opcode::JMP, 0);
                int false_pos = current_pos();
                emit(vm::Opcode::IMM, result_reg, 0, 0);
                int end_pos = current_pos();
                patch(nonzero_jump, false_pos);
                patch(end_jump, end_pos);
            }
            return result_reg;
        }
        case ast::NodeKind::ArrayLit: {
            auto* arr = static_cast<ast::ArrayLitNode*>(node);
            int size_reg = next_reg_++;
            emit(vm::Opcode::IMM, size_reg, static_cast<int>(arr->elements.size()), 0);
            int result_reg = next_reg_++;
            emit(vm::Opcode::ARR_NEW, result_reg, size_reg, 0);
            for (size_t i = 0; i < arr->elements.size(); i++) {
                // Thu hồi thanh ghi tạm sau mỗi phần tử: nếu không, mảng dài sẽ vượt kNumRegs (128).
                int mark = next_reg_;
                int elem_reg = gen_expr(arr->elements[i].get());
                int idx_reg = next_reg_++;
                emit(vm::Opcode::IMM, idx_reg, static_cast<int>(i), 0);
                emit(vm::Opcode::ARR_SET, result_reg, idx_reg, elem_reg);
                next_reg_ = mark;
            }
            return result_reg;
        }
        case ast::NodeKind::IndexExpr: {
            auto* idx = static_cast<ast::IndexExprNode*>(node);
            int obj_reg = gen_expr(idx->object.get());
            int index_reg = gen_expr(idx->index.get());
            int result_reg = next_reg_++;
            emit(vm::Opcode::ARR_GET, obj_reg, index_reg, result_reg);
            return result_reg;
        }
        case ast::NodeKind::Identifier: {
            auto* id = static_cast<ast::IdentifierNode*>(node);
            int var_reg = get_var_reg(id->name);
            if (var_reg >= 0) {
                int reg = next_reg_++;
                if (ref_regs_.count(var_reg)) {
                    // ref: thanh ghi giữ địa chỉ của x → đọc giá trị của x.
                    instructions_.emplace_back(vm::Opcode::LOAD, var_reg, reg, 0);
                } else {
                    instructions_.emplace_back(vm::Opcode::MOV, reg, var_reg, 0);
                }
                return reg;
            }
            int r = next_reg_++;
            instructions_.emplace_back(vm::Opcode::IMM, r, 0, 0);
            return r;
        }
        case ast::NodeKind::MemberExpr: {
            auto* member = static_cast<ast::MemberExprNode*>(node);
            int obj_reg = gen_expr(member->object.get());
            if (member->field_index < 0) throw std::runtime_error("Unknown field index for '" + member->field + "'");
            int result_reg = next_reg_++;
            instructions_.emplace_back(vm::Opcode::GETFIELD, obj_reg, member->field_index, result_reg);
            return result_reg;
        }
        case ast::NodeKind::FuncCall: {
            auto* call = static_cast<ast::FuncCallNode*>(node);
            if (class_names_.find(call->name) != class_names_.end()) {
                int result_reg = next_reg_++;
                int class_idx = add_string(call->name);
                auto fields_it = class_fields_.find(call->name);
                int field_count = fields_it == class_fields_.end() ? 0 : static_cast<int>(fields_it->second.size());
                instructions_.emplace_back(vm::Opcode::NEW, result_reg, class_idx, field_count);
                for (size_t i = 0; i < call->args.size(); i++) {
                    int arg_reg = gen_expr(call->args[i].get());
                    instructions_.emplace_back(vm::Opcode::SETFIELD, result_reg, static_cast<int>(i), arg_reg);
                }
                return result_reg;
            }

            if (call->receiver) {
                int result_reg = next_reg_++;
                std::string lookup_name = call->name;
                bool is_qualified = !call->qualified_name.empty();
                if (is_qualified) {
                    lookup_name = call->qualified_name;
                } else {
                    std::string receiver_base = base_type(call->receiver_type);
                    lookup_name = method_key(receiver_base, call->name);
                }
                auto it = function_table_.find(lookup_name);
                // mod::fn có bản native: không dùng thân module (stub) mà gọi native.
                bool known_user = !routes_to_native(lookup_name) && it != function_table_.end();
                int target = known_user ? it->second : -1 - add_string(lookup_name);

                // SNAPSHOT window trước khi xếp receiver/args vào param regs.
                instructions_.emplace_back(vm::Opcode::SNAPSHOT);
                auto pit = function_param_regs_.find(lookup_name);

                if (!is_qualified) {
                    // Method thật: receiver → param[0], args → param[i+1].
                    if (known_user && pit != function_param_regs_.end() && !pit->second.empty()) {
                        int receiver_reg = gen_expr(call->receiver.get());
                        instructions_.emplace_back(vm::Opcode::MOV, pit->second[0], receiver_reg, 0);
                        for (size_t i = 0; i < call->args.size(); i++) {
                            int arg_reg = gen_expr(call->args[i].get());
                            int dst = (i + 1 < pit->second.size()) ? pit->second[i + 1] : static_cast<int>(i + 2);
                            instructions_.emplace_back(vm::Opcode::MOV, dst, arg_reg, 0);
                        }
                    } else {
                        int receiver_reg = gen_expr(call->receiver.get());
                        instructions_.emplace_back(vm::Opcode::MOV, 1, receiver_reg, 0);
                        for (size_t i = 0; i < call->args.size() && i < 14; i++) {
                            int arg_reg = gen_expr(call->args[i].get());
                            instructions_.emplace_back(vm::Opcode::MOV, static_cast<int>(i + 2), arg_reg, 0);
                        }
                    }
                    instructions_.emplace_back(vm::Opcode::CALL, result_reg, target, static_cast<int>(call->args.size() + 1));
                } else {
                    // Qualified (mod::fn): receiver là namespace qualifier —
                    // KHÔNG chiếm param[0]; args → param[i] thẳng.
                    if (known_user && pit != function_param_regs_.end()) {
                        for (size_t i = 0; i < call->args.size(); i++) {
                            int arg_reg = gen_expr(call->args[i].get());
                            int dst = (i < pit->second.size()) ? pit->second[i] : static_cast<int>(i + 1);
                            instructions_.emplace_back(vm::Opcode::MOV, dst, arg_reg, 0);
                        }
                    } else {
                        // Hai pha: đánh giá hết đối số trước (lời gọi lồng nhau ghi đè r1..),
                        // rồi mới MOV vào r1.. ngay trước CALL.
                        std::vector<int> arg_regs;
                        for (size_t i = 0; i < call->args.size() && i < 15; i++) {
                            arg_regs.push_back(gen_expr(call->args[i].get()));
                        }
                        for (size_t i = 0; i < arg_regs.size(); i++) {
                            instructions_.emplace_back(vm::Opcode::MOV, static_cast<int>(i + 1), arg_regs[i], 0);
                        }
                    }
                    instructions_.emplace_back(vm::Opcode::CALL, result_reg, target, static_cast<int>(call->args.size()));
                }
                return result_reg;
            }

            if (call->name == "cardinality" && call->qualified_name.empty() && call->args.size() == 1) {
                int arr_reg = gen_expr(call->args[0].get());
                int result_reg = next_reg_++;
                emit(vm::Opcode::ARR_LEN, arr_reg, 0, result_reg);
                return result_reg;
            }
            if (!is_module_function_available(call->name)) {
                throw std::runtime_error("Module function '" + call->name + "()' requires Incorporate '" + required_module_for_function(call->name) + "'");
            }
            std::string lookup_name = call->name;
            size_t dcolon = lookup_name.find("<->");
            if (dcolon != std::string::npos) {
                std::string mod = lookup_name.substr(0, dcolon);
                std::string sym = lookup_name.substr(dcolon + 3);
                auto sel_it = incorporated_selective_.find(mod);
                if (sel_it != incorporated_selective_.end()) {
                    bool allowed = false;
                    for (const auto& s : sel_it->second) if (s == sym) { allowed = true; break; }
                    if (!allowed) {
                        std::string only_list;
                        for (const auto& s : sel_it->second) {
                            if (!only_list.empty()) only_list += ", ";
                            only_list += s;
                        }
                        throw std::runtime_error("call to '" + mod + "<->" + sym + "' rejected: module '" + mod + "' was incorporated 'only " + only_list + "'");
                    }
                }
                // known_user_functions_ là tập định nghĩa biết trước (không phụ thuộc pass),
                // nên dùng nó để kiểm tra; function_table_ ở pass A chưa đầy đủ.
                if (function_table_.find(lookup_name) == function_table_.end() &&
                    !known_user_functions_.count(lookup_name)) {
                    throw std::runtime_error("call to '" + lookup_name + "': symbol not loaded (Incorporate '" + mod + "' may be missing)");
                }
            }
            int result_reg = next_reg_++;
            // Quyết định user/native phải giống nhau ở cả hai pass, nên dựa vào tập biết trước.
            // Dùng function_table_ ở đây làm layout pass A khác pass B với lời gọi tới hàm định nghĩa sau.
            bool is_user_fn = !routes_to_native(call->name) &&
                              (known_user_functions_.count(call->name) || function_table_.count(call->name));
            if (is_user_fn) {
                // Hàm user: SNAPSHOT window trước khi xếp args vào param regs
                // (tránh ghi đè param của chính hàm hiện tại khi đệ quy).
                instructions_.emplace_back(vm::Opcode::SNAPSHOT);
                auto pit = function_param_regs_.find(call->name);
                auto tit = function_table_.find(call->name);
                int target = tit != function_table_.end() ? tit->second : 0;  // pass A: chưa biết, pass B sẽ đúng
                // Hai pha: đối số lồng nhau (lời gọi con) không được ghi đè param đã xếp.
                std::vector<int> arg_regs;
                for (size_t i = 0; i < call->args.size(); i++) {
                    // Tham số origin_unsigned32 nhận literal tới 2^32-1 (như gán vào biến u32).
                    auto ptit = func_param_types_.find(call->name);
                    std::string ptype = (ptit != func_param_types_.end() && i < ptit->second.size())
                                            ? plain_type(ptit->second[i]) : std::string();
                    bool u32_param = ptype == "origin_unsigned32";
                    bool u64_param = ptype == "origin_unsigned64";
                    if (u32_param || u64_param) ++uns_ctx_;
                    if (u64_param) { ++wide_ctx_; ++uns64_ctx_; }
                    arg_regs.push_back(gen_expr(call->args[i].get()));
                    if (u32_param || u64_param) --uns_ctx_;
                    if (u64_param) { --wide_ctx_; --uns64_ctx_; }
                }
                for (size_t i = 0; i < arg_regs.size(); i++) {
                    int dst = (pit != function_param_regs_.end() && i < pit->second.size())
                                  ? pit->second[i]
                                  : static_cast<int>(i + 1);
                    instructions_.emplace_back(vm::Opcode::MOV, dst, arg_regs[i], 0);
                }
                instructions_.emplace_back(vm::Opcode::CALL, result_reg, target, static_cast<int>(call->args.size()));
            } else {
                // Native (print/range/math::*...): đối số vào r1.. như convention VM.
                std::string fname = call->name;
                if (fname == "revelation" && call->args.size() == 1 && is_u64(call->args[0].get())) {
                    fname = "__revelation_u64";  // in số không dấu 64 bit (VM)
                }
                int func_idx = add_string(fname);
                // Hai pha: đối số lồng nhau như akashic_read(h, spatial_measure(h)) không được ghi đè r1..
                std::vector<int> arg_regs;
                for (size_t i = 0; i < call->args.size() && i < 15; i++) {
                    int ar = gen_expr(call->args[i].get());
                    if (is_unsigned(call->args[i].get()) && !is_u64(call->args[i].get())) {
                        // u32 truyền cho hàm native: mask 32 bit không dấu (BITAND r, r với cờ uns).
                        int masked = next_reg_++;
                        instructions_.emplace_back(vm::Opcode::BITAND, masked, ar, ar);
                        instructions_.back().uns = true;
                        ar = masked;
                    }
                    arg_regs.push_back(ar);
                }
                for (size_t i = 0; i < arg_regs.size(); i++) {
                    instructions_.emplace_back(vm::Opcode::MOV, static_cast<int>(i + 1), arg_regs[i], 0);
                }
                instructions_.emplace_back(vm::Opcode::CALL, result_reg, -1 - func_idx, static_cast<int>(call->args.size()));
            }
            return result_reg;
        }
        default:
            return 0;
    }
}

std::vector<vm::Instruction> generate_code(ast::ProgramNode* program) {
    CodeGenerator gen;
    return gen.generate(program);
}

} // namespace codegen
