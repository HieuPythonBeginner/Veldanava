// Kiểm tra ownership / borrow theo phạm vi từ vựng (lexical scope).
//
// Mô hình (ghi chú cho người đọc, cũng là hợp đồng ngôn ngữ):
//   - `establish bond T r = &x;`  tạo borrow CHIA SẺ (đọc) của x. Trong khi r còn sống,
//     gán trực tiếp vào x (x = ..., x++, x += ...) là lỗi.
//   - Borrow sống đến hết scope chứa biến giữ nó (r), rồi được giải phóng.
//   - Biến giữ borrow không được sống lâu hơn biến được tham chiếu (dangling).
//   - `establish spatial_link_core_to T p = &x;` là con trỏ thô: không khóa, không kiểm tra alias
//     (giữ nguyên ngữ nghĩa cũ). Vẫn bị chặn nếu x chết trước p.
//   - Ghi qua `*p` khi có ref còn sống được phép (ref là view của x).
#include "ownership.h"
#include "ast/ast.h"
#include <unordered_map>
#include <string>
#include <vector>
#include <stdexcept>

namespace ownership {

struct VarInfo {
    std::string type;
    bool is_mutable = true;
    int borrow_count = 0;   // số borrow CHIA SẺ đang sống trên biến này
    int depth = 0;          // độ sâu scope nơi biến được khai báo
};

struct Borrow {
    std::string target;
    int target_depth = 0;
    bool shared = false;
};

struct HeldBorrow {
    std::string holder;
    Borrow borrow;
};

struct Frame {
    std::vector<std::string> names;      // biến khai báo trong frame này
    std::vector<HeldBorrow> held;        // borrow do biến trong frame này giữ
};

struct OwnershipState {
    // Mỗi tên là một ngăn xếp: khai báo lồng (shadowing) được đẩy/bật theo scope.
    std::unordered_map<std::string, std::vector<VarInfo>> vars;
    std::vector<Frame> frames;
};

static OwnershipState state;

// Kiểu trả về của các hàm top-level (điền ở case Program trước khi kiểm tra thân hàm).
static std::unordered_map<std::string, std::string> g_func_return_types;

static bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

static bool is_pointer_type(const std::string& type) { return starts_with(type, "spatial_link_core_to "); }
static bool is_reference_type(const std::string& type) { return starts_with(type, "bond "); }

static std::string pointee_type(const std::string& type) {
    if (is_pointer_type(type) || is_reference_type(type)) {
        return type.substr(is_pointer_type(type) ? 21 : 5);
    }
    return type;
}

static VarInfo* lookup(const std::string& name) {
    auto it = state.vars.find(name);
    if (it == state.vars.end() || it->second.empty()) return nullptr;
    return &it->second.back();
}

static int current_depth() { return static_cast<int>(state.frames.size()); }

static void push_frame() { state.frames.emplace_back(); }

static void declare(const std::string& name, const std::string& type, bool is_mutable) {
    if (state.frames.empty()) push_frame();
    VarInfo info;
    info.type = type;
    info.is_mutable = is_mutable;
    info.depth = current_depth();
    state.vars[name].push_back(info);
    state.frames.back().names.push_back(name);
}

static void pop_frame() {
    if (state.frames.empty()) return;
    Frame frame = std::move(state.frames.back());
    state.frames.pop_back();

    // Giải phóng các borrow mà biến của frame này đang giữ.
    for (const auto& held : frame.held) {
        if (!held.borrow.shared) continue;
        auto it = state.vars.find(held.borrow.target);
        if (it == state.vars.end()) continue;
        for (auto& info : it->second) {
            if (info.depth == held.borrow.target_depth && info.borrow_count > 0) {
                info.borrow_count--;
                break;
            }
        }
    }
    // Bật các biến của frame này khỏi bảng.
    for (const auto& name : frame.names) {
        auto it = state.vars.find(name);
        if (it == state.vars.end()) continue;
        if (!it->second.empty()) it->second.pop_back();
        if (it->second.empty()) state.vars.erase(it);
    }
}

static std::string type_of(ast::Node* node) {
    if (!node) return "nihility";
    switch (node->kind) {
        case ast::NodeKind::Identifier: {
            auto* id = static_cast<ast::IdentifierNode*>(node);
            VarInfo* info = lookup(id->name);
            return info ? info->type : "nihility";
        }
        case ast::NodeKind::UnaryExpr: {
            auto* unary = static_cast<ast::UnaryExprNode*>(node);
            if (unary->op == ast::UnaryOp::Inc || unary->op == ast::UnaryOp::Dec) {
                return type_of(unary->operand.get());
            }
            if (unary->op == ast::UnaryOp::AddressOf) {
                return "spatial_link_core_to " + type_of(unary->operand.get());
            }
            if (unary->op == ast::UnaryOp::Deref) {
                return pointee_type(type_of(unary->operand.get()));
            }
            return "nihility";
        }
        case ast::NodeKind::BinaryExpr: {
            auto* bin = static_cast<ast::BinaryExprNode*>(node);
            if (bin->op == ast::BinaryOp::Assign ||
                bin->op == ast::BinaryOp::AddAssign ||
                bin->op == ast::BinaryOp::SubAssign ||
                bin->op == ast::BinaryOp::MulAssign ||
                bin->op == ast::BinaryOp::DivAssign ||
                bin->op == ast::BinaryOp::ModAssign) {
                return type_of(bin->right.get());
            }
            return "origin_integer32";
        }
        case ast::NodeKind::FuncCall: {
            auto* call = static_cast<ast::FuncCallNode*>(node);
            auto it = g_func_return_types.find(call->name);
            if (it == g_func_return_types.end()) return "nihility";  // hàm không rõ/không trả về
            return it->second.empty() ? std::string("nihility") : it->second;
        }
        default:
            return "nihility";
    }
}

static bool is_lvalue(ast::Node* node) {
    if (!node) return false;
    if (node->kind == ast::NodeKind::UnaryExpr) {
        auto* unary = static_cast<ast::UnaryExprNode*>(node);
        return unary->op == ast::UnaryOp::Deref;
    }
    return node->kind == ast::NodeKind::Identifier ||
           node->kind == ast::NodeKind::MemberExpr ||
           node->kind == ast::NodeKind::IndexExpr;
}

static std::string lvalue_name(ast::Node* node) {
    if (!node) return "";
    if (node->kind == ast::NodeKind::Identifier) {
        return static_cast<ast::IdentifierNode*>(node)->name;
    }
    if (node->kind == ast::NodeKind::MemberExpr) {
        auto* member = static_cast<ast::MemberExprNode*>(node);
        return lvalue_name(member->object.get());
    }
    if (node->kind == ast::NodeKind::IndexExpr) {
        // arr[i] = v là ghi vào arr: khóa theo biến mảng gốc.
        auto* idx = static_cast<ast::IndexExprNode*>(node);
        return lvalue_name(idx->object.get());
    }
    if (node->kind == ast::NodeKind::UnaryExpr) {
        auto* unary = static_cast<ast::UnaryExprNode*>(node);
        if (unary->op == ast::UnaryOp::Deref) {
            return lvalue_name(unary->operand.get());
        }
        return "";
    }
    return "";
}

static bool is_assignment_op(ast::BinaryOp op) {
    return op == ast::BinaryOp::Assign || op == ast::BinaryOp::AddAssign ||
           op == ast::BinaryOp::SubAssign || op == ast::BinaryOp::MulAssign ||
           op == ast::BinaryOp::DivAssign || op == ast::BinaryOp::ModAssign;
}

// Gán/tăng trực tiếp vào biến đang bị borrow chia sẻ giữ là lỗi.
static void check_direct_write(const std::string& name) {
    VarInfo* info = lookup(name);
    if (info && info->borrow_count > 0) {
        throw std::runtime_error("Cannot assign to borrowed variable '" + name + "'");
    }
}


static void validate_expression(ast::Node* node) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::BinaryExpr: {
            auto* bin = static_cast<ast::BinaryExprNode*>(node);
            validate_expression(bin->left.get());
            validate_expression(bin->right.get());
            if (is_assignment_op(bin->op)) {
                if (!is_lvalue(bin->left.get())) {
                    throw std::runtime_error("ownership: Invalid assignment target");
                }
                std::string name = lvalue_name(bin->left.get());
                VarInfo* info = name.empty() ? nullptr : lookup(name);
                bool direct_or_element = bin->left->kind == ast::NodeKind::Identifier ||
                                         bin->left->kind == ast::NodeKind::IndexExpr;
                if (direct_or_element && info) {
                    check_direct_write(name);
                    if (!info->is_mutable) {
                        throw std::runtime_error("Cannot assign to const variable '" + name + "'");
                    }
                }
                if (bin->left->kind == ast::NodeKind::UnaryExpr) {
                    auto* unary = static_cast<ast::UnaryExprNode*>(bin->left.get());
                    if (unary->op == ast::UnaryOp::Deref && is_reference_type(type_of(unary->operand.get()))) {
                        throw std::runtime_error("ownership: Cannot assign through immutable reference");
                    }
                }
            }
            break;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* unary = static_cast<ast::UnaryExprNode*>(node);
            validate_expression(unary->operand.get());
            if (unary->op == ast::UnaryOp::AddressOf) {
                if (!is_lvalue(unary->operand.get())) {
                    throw std::runtime_error("Address-of requires an lvalue");
                }
            }
            if (unary->op == ast::UnaryOp::Deref && is_reference_type(type_of(unary->operand.get()))) {
                throw std::runtime_error("Cannot dereference immutable reference as mutable");
            }
            if (unary->op == ast::UnaryOp::Inc || unary->op == ast::UnaryOp::Dec) {
                if (!is_lvalue(unary->operand.get())) {
                    throw std::runtime_error("ownership: Invalid increment/decrement target");
                }
                std::string name = lvalue_name(unary->operand.get());
                VarInfo* info = name.empty() ? nullptr : lookup(name);
                if (info && unary->operand->kind == ast::NodeKind::Identifier) {
                    if (!info->is_mutable) {
                        throw std::runtime_error("Cannot increment/decrement const variable '" + name + "'");
                    }
                    if (info->borrow_count > 0) {
                        throw std::runtime_error("Cannot increment/decrement borrowed variable '" + name + "'");
                    }
                }
            }
            break;
        }
        case ast::NodeKind::MemberExpr:
            validate_expression(static_cast<ast::MemberExprNode*>(node)->object.get());
            break;
        case ast::NodeKind::FuncCall: {
            auto* call = static_cast<ast::FuncCallNode*>(node);
            validate_expression(call->receiver.get());
            for (auto& arg : call->args) validate_expression(arg.get());
            break;
        }
        default:
            break;
    }
}

// Tạo borrow khi khai báo `establish T x = &y;`.
static void register_declaration_borrow(const std::string& holder, const std::string& holder_type,
                                        ast::Node* initializer) {
    if (!initializer || initializer->kind != ast::NodeKind::UnaryExpr) return;
    auto* unary = static_cast<ast::UnaryExprNode*>(initializer);
    if (unary->op != ast::UnaryOp::AddressOf || !is_lvalue(unary->operand.get())) return;

    std::string target = lvalue_name(unary->operand.get());
    VarInfo* info = target.empty() ? nullptr : lookup(target);
    if (!info) return;

    if (info->depth > current_depth()) {
        throw std::runtime_error("ownership: '" + target + "' does not live long enough: '" + holder +
                                 "' outlives it");
    }

    Borrow borrow;
    borrow.target = target;
    borrow.target_depth = info->depth;
    borrow.shared = is_reference_type(holder_type);
    if (borrow.shared) {
        info->borrow_count++;
    }
    state.frames.back().held.push_back({holder, borrow});
}

static void validate_statement(ast::Node* node) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::VarDecl: {
            auto* decl = static_cast<ast::VarDeclNode*>(node);
            if (decl->initializer) validate_expression(decl->initializer.get());
            std::string type = decl->type.empty()
                                   ? (decl->initializer ? type_of(decl->initializer.get()) : "nihility")
                                   : decl->type;
            register_declaration_borrow(decl->name, type, decl->initializer.get());
            declare(decl->name, type, decl->is_mutable);
            break;
        }
        case ast::NodeKind::Program: {
            // Trước đây case này không tồn tại nên pass ownership không kiểm tra gì.
            auto* program = static_cast<ast::ProgramNode*>(node);
            g_func_return_types.clear();
            for (auto& stmt : program->statements) {
                if (stmt->kind == ast::NodeKind::FuncDef) {
                    auto* f = static_cast<ast::FuncDefNode*>(stmt.get());
                    g_func_return_types[f->name] = f->return_type;
                } else if (stmt->kind == ast::NodeKind::GenesisDecl) {
                    auto* d = static_cast<ast::GenesisDeclNode*>(stmt.get());
                    if (d->kind == "invoke") g_func_return_types[d->name] = d->return_type;
                }
            }
            for (auto& stmt : program->statements) validate_statement(stmt.get());
            break;
        }
        case ast::NodeKind::BinaryExpr:
            validate_expression(node);
            break;
        case ast::NodeKind::Block: {
            push_frame();
            auto* block = static_cast<ast::BlockNode*>(node);
            for (auto& stmt : block->statements) validate_statement(stmt.get());
            pop_frame();
            break;
        }
        case ast::NodeKind::IfStmt: {
            auto* stmt = static_cast<ast::IfStmtNode*>(node);
            validate_expression(stmt->condition.get());
            validate_statement(stmt->then_block.get());
            if (stmt->else_block) {
                validate_statement(stmt->else_block.get());
            }
            for (auto& [cond, body] : stmt->elif_chain) {
                validate_expression(cond.get());
                validate_statement(body.get());
            }
            break;
        }
        case ast::NodeKind::WhileStmt: {
            auto* stmt = static_cast<ast::WhileStmtNode*>(node);
            validate_expression(stmt->condition.get());
            validate_statement(stmt->body.get());
            break;
        }
        case ast::NodeKind::ForStmt: {
            auto* stmt = static_cast<ast::ForStmtNode*>(node);
            validate_expression(stmt->bound.get());
            push_frame();
            if (!stmt->iterator.empty()) declare(stmt->iterator, "origin_integer32", true);
            validate_statement(stmt->body.get());
            pop_frame();
            break;
        }
        case ast::NodeKind::SwitchStmt: {
            auto* sw = static_cast<ast::SwitchStmtNode*>(node);
            validate_expression(sw->condition.get());
            for (auto& sw_case : sw->cases) {
                if (sw_case.pattern) {
                    validate_expression(sw_case.pattern.get());
                }
                validate_statement(sw_case.body.get());
            }
            break;
        }
        case ast::NodeKind::FuncDef: {
            // FuncDefNode (không phải GenesisDeclNode — ép kiểu sai gây segfault).
            auto* func = static_cast<ast::FuncDefNode*>(node);
            push_frame();
            for (const auto& [name, type] : func->params) {
                declare(name, type, true);
            }
            if (func->body) validate_statement(func->body.get());
            pop_frame();
            break;
        }
        case ast::NodeKind::GenesisDecl: {
            auto* decl = static_cast<ast::GenesisDeclNode*>(node);
            if (decl->kind == "genus" || decl->kind == "composaggregate") break;
            push_frame();
            for (const auto& [name, type] : decl->params) {
                declare(name, type, true);
            }
            if (decl->body) validate_statement(decl->body.get());
            pop_frame();
            break;
        }
        case ast::NodeKind::ExprStmt:
            validate_statement(static_cast<ast::ExprStmtNode*>(node)->expression.get());
            break;
        case ast::NodeKind::FuncCall:
        case ast::NodeKind::Identifier:
        case ast::NodeKind::MemberExpr:
        case ast::NodeKind::UnaryExpr:
            validate_expression(node);
            break;
        default:
            break;
    }
}

void init() {
    state.vars.clear();
    state.frames.clear();
    push_frame();  // frame toàn cục
}

void enter_scope() {
    push_frame();
}

void exit_scope() {
    pop_frame();
}

void register_mutable(const std::string& name) {
    VarInfo* info = lookup(name);
    if (info) info->is_mutable = true;
}

void register_borrow(const std::string& name) {
    VarInfo* info = lookup(name);
    if (info) info->borrow_count++;
}

bool is_mutable(const std::string& name) {
    VarInfo* info = lookup(name);
    return info != nullptr && info->is_mutable;
}

int borrow_count(const std::string& name) {
    VarInfo* info = lookup(name);
    return info ? info->borrow_count : 0;
}

void validate_ast(ast::Node* node) {
    if (state.frames.empty()) push_frame();
    validate_statement(node);
    check_heap(node);
}

}  // namespace ownership
