#include "jit.h"
#include "../../frontend/ast/ast.h"

#include <iostream>
#include <stdexcept>
#include <sstream>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>

namespace jit {

static const int OP_NOP = 0;
static const int OP_PUSH_INT = 1;
static const int OP_PUSH_STR = 2;
static const int OP_LOAD = 3;
static const int OP_STORE = 4;
static const int OP_ADD = 5;
static const int OP_SUB = 6;
static const int OP_MUL = 7;
static const int OP_DIV = 8;
static const int OP_CALL = 9;
static const int OP_RET = 10;
static const int OP_JMP = 11;
static const int OP_JZ = 12;
static const int OP_PRINT = 13;
static const int OP_HALT = 14;
static const int OP_DUP = 15;
static const int OP_POP = 16;
static const int OP_CMP_EQ = 17;
static const int OP_CMP_LT = 18;
static const int OP_CMP_GT = 19;
static const int OP_AND = 20;
static const int OP_OR = 21;
static const int OP_NOT = 22;
static const int OP_NEG = 23;
static const int OP_CONST_FOLD = 24;
static const int OP_MARK_INLINE = 25;
static const int OP_MARK_VECTOR = 26;
static const int OP_MARK_PARALLEL = 27;
static const int OP_MARK_UNROLL = 28;
static const int OP_FAST_MATH = 29;
static const int OP_SPAWN = 30;
static const int OP_BARRIER = 31;
static const int OP_PREFETCH = 32;
static const int OP_REMOTE = 33;
static const int OP_DISTRIBUTE = 34;

static void emit(std::vector<int>& code, int opcode, int arg1 = 0, int arg2 = 0, int arg3 = 0) {
    code.push_back(opcode);
    code.push_back(arg1);
    code.push_back(arg2);
    code.push_back(arg3);
}

static void emit_string(std::vector<int>& code, std::vector<std::string>& strings, const std::string& s) {
    size_t idx = strings.size();
    strings.push_back(s);
    emit(code, OP_PUSH_STR, static_cast<int>(idx));
}

static bool is_literal(const ast::Node* n) {
    return n && n->kind == ast::NodeKind::Literal;
}

static long long literal_int(const ast::Node* n) {
    auto* lit = static_cast<const ast::LiteralNode*>(n);
    if (lit->lit_kind == ast::LiteralKind::Int) return std::stoll(lit->value);
    if (lit->lit_kind == ast::LiteralKind::Bool) return lit->value == "true" ? 1 : 0;
    if (lit->lit_kind == ast::LiteralKind::Char) return lit->value.empty() ? 0 : lit->value[0];
    return 0;
}

static double literal_float(const ast::Node* n) {
    auto* lit = static_cast<const ast::LiteralNode*>(n);
    if (lit->lit_kind == ast::LiteralKind::Float) return std::stod(lit->value);
    return std::stoll(lit->value);
}

class JITCompiler {
public:
    std::vector<int> compile(ast::ProgramNode* program) {
        program_ = program;
        optimize_ignite_ = false;
        optimize_overdrive_ = false;
        optimize_scorch_ = false;
        burst_funcs_.clear();
        accelerate_loops_.clear();
        defined_funcs_.clear();

        for (auto& s : program_->statements) {
            if (s->kind == ast::NodeKind::FuncDef) {
                auto* fd = static_cast<ast::FuncDefNode*>(s.get());
                defined_funcs_.insert(fd->name);
            }
        }

        collect_flags(program_);

        emit(code_, OP_NOP);
        emit_string(code_, strings_, "print");

        for (auto& stmt : program_->statements) {
            compile_stmt(stmt.get());
        }
        emit(code_, OP_HALT);

        if (optimize_ignite_) {
            constant_fold_pass();
        }
        if (optimize_overdrive_) {
            unroll_small_loops_pass();
        }

        std::cout << "[Velgrynd JIT] optimize=";
        if (optimize_ignite_) std::cout << "ignite";
        if (optimize_overdrive_) std::cout << "+overdrive";
        if (optimize_scorch_) std::cout << "+scorch";
        std::cout << " instr=" << (code_.size() / 4) << "\n";

        return code_;
    }

private:
    ast::ProgramNode* program_ = nullptr;
    std::vector<int> code_;
    std::vector<std::string> strings_;
    bool optimize_ignite_ = false;
    bool optimize_overdrive_ = false;
    bool optimize_scorch_ = false;

    std::unordered_map<std::string, bool> burst_funcs_;
    std::unordered_map<std::string, bool> accelerate_loops_;
    std::unordered_set<std::string> defined_funcs_;

    void jit_error(const std::string& msg) {
        throw std::runtime_error("[Velgrynd JIT ERROR] " + msg);
    }

    bool is_small_loop(const ast::Node* node) {
        if (!node) return false;
        if (node->kind == ast::NodeKind::WhileStmt) {
            auto* w = static_cast<const ast::WhileStmtNode*>(node);
            int count = 0;
            for (auto& s : w->body->statements) count++;
            return count <= 4;
        }
        if (node->kind == ast::NodeKind::ForStmt) {
            auto* f = static_cast<const ast::ForStmtNode*>(node);
            int count = 0;
            for (auto& s : f->body->statements) count++;
            return count <= 4;
        }
        if (node->kind == ast::NodeKind::InfernoForStmt) {
            auto* f = static_cast<const ast::InfernoForStmtNode*>(node);
            int count = 0;
            for (auto& s : f->body->statements) count++;
            return count <= 4;
        }
        return false;
    }

    void unroll_small_loops_pass() {
        size_t instr_count = code_.size() / 4;
        std::vector<int> unrolled;
        for (size_t i = 0; i < instr_count; i++) {
            int op = code_[i * 4];
            int a1 = code_[i * 4 + 1];
            int a2 = code_[i * 4 + 2];
            int a3 = code_[i * 4 + 3];
            if (op == OP_MARK_UNROLL && i + 1 < instr_count) {
                size_t block_start = i + 1;
                size_t block_end = block_start;
                int depth = 1;
                while (block_end < instr_count && depth > 0) {
                    int cur_op = code_[block_end * 4];
                    if (cur_op == OP_MARK_UNROLL) depth++;
                    if (cur_op == OP_MARK_UNROLL && block_end > block_start) depth--;
                    if (depth > 0) block_end++;
                }
                size_t repeat = 4;
                for (size_t r = 0; r < repeat; r++) {
                    for (size_t j = block_start; j < block_end; j++) {
                        unrolled.push_back(code_[j * 4]);
                        unrolled.push_back(code_[j * 4 + 1]);
                        unrolled.push_back(code_[j * 4 + 2]);
                        unrolled.push_back(code_[j * 4 + 3]);
                    }
                }
                i = block_end - 1;
            } else {
                unrolled.push_back(op);
                unrolled.push_back(a1);
                unrolled.push_back(a2);
                unrolled.push_back(a3);
            }
        }
        code_ = unrolled;
    }

    void collect_flags(ast::Node* node) {
        if (!node) return;
        switch (node->kind) {
            case ast::NodeKind::Program:
                for (auto& s : static_cast<ast::ProgramNode*>(node)->statements) collect_flags(s.get());
                break;
            case ast::NodeKind::Block:
                for (auto& s : static_cast<ast::BlockNode*>(node)->statements) collect_flags(s.get());
                break;
            case ast::NodeKind::IgniteStmt:
                optimize_ignite_ = true;
                break;
            case ast::NodeKind::OverdriveStmt:
                optimize_overdrive_ = true;
                break;
            case ast::NodeKind::ScorchStmt:
                optimize_scorch_ = true;
                break;
            case ast::NodeKind::BurstStmt: {
                auto* b = static_cast<ast::BurstStmtNode*>(node);
                burst_funcs_[b->func_name] = true;
                break;
            }
            case ast::NodeKind::AccelerateStmt: {
                auto* a = static_cast<ast::AccelerateStmtNode*>(node);
                if (a->loop->kind == ast::NodeKind::WhileStmt) {
                    auto* w = static_cast<ast::WhileStmtNode*>(a->loop.get());
                    if (w->condition && w->condition->kind == ast::NodeKind::Identifier) {
                        accelerate_loops_[static_cast<ast::IdentifierNode*>(w->condition.get())->name] = true;
                    }
                } else if (a->loop->kind == ast::NodeKind::ForStmt) {
                    accelerate_loops_[static_cast<ast::ForStmtNode*>(a->loop.get())->var] = true;
                }
                break;
            }
            case ast::NodeKind::WhileStmt:
                collect_flags(static_cast<ast::WhileStmtNode*>(node)->condition.get());
                collect_flags(static_cast<ast::WhileStmtNode*>(node)->body.get());
                break;
            case ast::NodeKind::ForStmt:
                collect_flags(static_cast<ast::ForStmtNode*>(node)->iterable.get());
                collect_flags(static_cast<ast::ForStmtNode*>(node)->body.get());
                break;
            case ast::NodeKind::InfernoForStmt:
                collect_flags(static_cast<ast::InfernoForStmtNode*>(node)->iterable.get());
                collect_flags(static_cast<ast::InfernoForStmtNode*>(node)->body.get());
                break;
            case ast::NodeKind::IfStmt: {
                auto* i = static_cast<ast::IfStmtNode*>(node);
                collect_flags(i->condition.get());
                collect_flags(i->then_block.get());
                for (auto& ef : i->elifs) {
                    collect_flags(ef.first.get());
                    collect_flags(ef.second.get());
                }
                collect_flags(i->else_block.get());
                break;
            }
            default:
                break;
        }
    }

    void compile_stmt(ast::Node* node) {
        if (!node) return;
        switch (node->kind) {
            case ast::NodeKind::VarDecl: {
                auto* v = static_cast<ast::VarDeclNode*>(node);
                if (v->initializer) compile_expr(v->initializer.get());
                emit(code_, OP_STORE);
                emit_string(code_, strings_, v->name);
                break;
            }
            case ast::NodeKind::Assign: {
                auto* a = static_cast<ast::AssignNode*>(node);
                compile_expr(a->value.get());
                if (a->target->kind == ast::NodeKind::Identifier) {
                    emit(code_, OP_STORE);
                    emit_string(code_, strings_, static_cast<ast::IdentifierNode*>(a->target.get())->name);
                } else if (a->target->kind == ast::NodeKind::MemberExpr) {
                    compile_expr(a->target.get());
                    emit(code_, OP_STORE);
                    emit_string(code_, strings_, "member");
                }
                break;
            }
            case ast::NodeKind::ExprStmt: {
                auto* e = static_cast<ast::ExprStmtNode*>(node);
                compile_expr(e->expression.get());
                emit(code_, OP_POP);
                break;
            }
            case ast::NodeKind::IfStmt: {
                auto* i = static_cast<ast::IfStmtNode*>(node);
                compile_expr(i->condition.get());
                int jz_idx = static_cast<int>(code_.size());
                emit(code_, OP_JZ, 0);
                compile_block(i->then_block.get());
                int after_then = static_cast<int>(code_.size());
                emit(code_, OP_JMP, 0);
                code_[jz_idx + 1] = after_then - jz_idx;
                for (auto& ef : i->elifs) {
                    compile_expr(ef.first.get());
                    int jz2 = static_cast<int>(code_.size());
                    emit(code_, OP_JZ, 0);
                    compile_block(ef.second.get());
                    int after_elif = static_cast<int>(code_.size());
                    emit(code_, OP_JMP, 0);
                    code_[jz2 + 1] = after_elif - jz2;
                }
                if (i->else_block) {
                    compile_block(i->else_block.get());
                }
                int after_all = static_cast<int>(code_.size());
                code_[after_then + 1] = after_all - after_then;
                break;
            }
            case ast::NodeKind::WhileStmt: {
                auto* w = static_cast<ast::WhileStmtNode*>(node);
                int loop_start = static_cast<int>(code_.size());
                compile_expr(w->condition.get());
                int jz_idx = static_cast<int>(code_.size());
                emit(code_, OP_JZ, 0);
                compile_block(w->body.get());
                emit(code_, OP_JMP, loop_start - (static_cast<int>(code_.size()) + 1));
                code_[jz_idx + 1] = static_cast<int>(code_.size()) - jz_idx;
                break;
            }
            case ast::NodeKind::ForStmt: {
                auto* f = static_cast<ast::ForStmtNode*>(node);
                compile_expr(f->iterable.get());
                emit_string(code_, strings_, f->var);
                emit(code_, OP_STORE);
                compile_block(f->body.get());
                break;
            }
            case ast::NodeKind::InfernoForStmt: {
                auto* f = static_cast<ast::InfernoForStmtNode*>(node);
                if (f->iterable->kind == ast::NodeKind::ArrayLit) {
                    auto* arr = static_cast<ast::ArrayLitNode*>(f->iterable.get());
                    for (size_t idx = 0; idx < arr->elements.size(); idx++) {
                        emit(code_, OP_PUSH_INT, static_cast<int>(idx));
                        emit_string(code_, strings_, f->var);
                        emit(code_, OP_STORE);
                        compile_block(f->body.get());
                    }
                } else if (is_literal(f->iterable.get())) {
                    auto* lit = static_cast<ast::LiteralNode*>(f->iterable.get());
                    long long count = std::stoll(lit->value);
                    for (long long idx = 0; idx < count; idx++) {
                        emit(code_, OP_PUSH_INT, static_cast<int>(idx));
                        emit_string(code_, strings_, f->var);
                        emit(code_, OP_STORE);
                        compile_block(f->body.get());
                    }
                } else {
                    jit_error("inferno for requires literal iterable or array");
                }
                break;
            }
            case ast::NodeKind::ReturnStmt: {
                auto* r = static_cast<ast::ReturnStmtNode*>(node);
                if (r->value) compile_expr(r->value.get());
                emit(code_, OP_RET);
                break;
            }
            case ast::NodeKind::FuncDef: {
                auto* fd = static_cast<ast::FuncDefNode*>(node);
                if (fd->kind == "func") {
                    std::string label = "fn_" + fd->name;
                    emit(code_, OP_NOP);
                    emit_string(code_, strings_, label);
                    for (auto& s : fd->body->statements) compile_stmt(s.get());
                    emit(code_, OP_RET);
                }
                break;
            }
            case ast::NodeKind::BreakStmt:
                emit(code_, OP_JMP, 0);
                break;
            case ast::NodeKind::ContinueStmt:
                emit(code_, OP_JMP, 0);
                break;
            case ast::NodeKind::IgniteStmt:
                emit(code_, OP_CONST_FOLD, 1);
                emit(code_, OP_NOP);
                break;
            case ast::NodeKind::OverdriveStmt:
                emit(code_, OP_MARK_UNROLL);
                emit(code_, OP_NOP);
                break;
            case ast::NodeKind::ScorchStmt:
                emit(code_, OP_FAST_MATH);
                emit(code_, OP_NOP);
                break;
            case ast::NodeKind::BurstStmt: {
                auto* b = static_cast<ast::BurstStmtNode*>(node);
                if (defined_funcs_.find(b->func_name) == defined_funcs_.end()) {
                    jit_error("burst references undefined function: " + b->func_name);
                }
                burst_funcs_[b->func_name] = true;
                emit(code_, OP_MARK_INLINE);
                emit_string(code_, strings_, b->func_name);
                emit(code_, OP_NOP);
                break;
            }
            case ast::NodeKind::ParallelBlock: {
                auto* p = static_cast<ast::ParallelBlockNode*>(node);
                emit(code_, OP_SPAWN);
                for (auto& s : p->body->statements) {
                    compile_stmt(s.get());
                }
                emit(code_, OP_BARRIER);
                break;
            }
            case ast::NodeKind::AccelerateStmt: {
                auto* a = static_cast<ast::AccelerateStmtNode*>(node);
                emit(code_, OP_MARK_VECTOR);
                compile_stmt(a->loop.get());
                emit(code_, OP_MARK_VECTOR);
                break;
            }
            case ast::NodeKind::BlazeStmt: {
                auto* b = static_cast<ast::BlazeStmtNode*>(node);
                emit_string(code_, strings_, b->resource);
                emit(code_, OP_PREFETCH);
                break;
            }
            case ast::NodeKind::WarpStmt: {
                auto* w = static_cast<ast::WarpStmtNode*>(node);
                emit_string(code_, strings_, w->target);
                emit(code_, OP_REMOTE);
                break;
            }
            case ast::NodeKind::LeapStmt: {
                auto* l = static_cast<ast::LeapStmtNode*>(node);
                emit_string(code_, strings_, l->cluster);
                emit(code_, OP_DISTRIBUTE);
                break;
            }
            default:
                break;
        }
    }

    void compile_block(ast::BlockNode* block) {
        if (!block) return;
        for (auto& s : block->statements) compile_stmt(s.get());
    }

    void compile_expr(ast::Node* node) {
        if (!node) return;
        switch (node->kind) {
            case ast::NodeKind::Literal: {
                auto* lit = static_cast<ast::LiteralNode*>(node);
                if (lit->lit_kind == ast::LiteralKind::Int) {
                    emit(code_, OP_PUSH_INT, static_cast<int>(std::stoll(lit->value)));
                } else if (lit->lit_kind == ast::LiteralKind::Float) {
                    emit(code_, OP_PUSH_INT, static_cast<int>(std::stod(lit->value) * 1000));
                } else if (lit->lit_kind == ast::LiteralKind::Bool) {
                    emit(code_, OP_PUSH_INT, lit->value == "true" ? 1 : 0);
                } else if (lit->lit_kind == ast::LiteralKind::String) {
                    emit_string(code_, strings_, lit->value);
                } else {
                    emit(code_, OP_PUSH_INT, 0);
                }
                break;
            }
            case ast::NodeKind::Identifier: {
                auto* id = static_cast<ast::IdentifierNode*>(node);
                if (id->name == "true" || id->name == "false") {
                    emit(code_, OP_PUSH_INT, id->name == "true" ? 1 : 0);
                } else {
                    emit(code_, OP_LOAD);
                    emit_string(code_, strings_, id->name);
                }
                break;
            }
            case ast::NodeKind::BinaryExpr: {
                auto* b = static_cast<ast::BinaryExprNode*>(node);
                if (optimize_ignite_ && is_literal(b->left.get()) && is_literal(b->right.get())) {
                    long long l = literal_int(b->left.get());
                    long long r = literal_int(b->right.get());
                    long long res = 0;
                    switch (b->op) {
                        case ast::BinaryOp::Add: res = l + r; break;
                        case ast::BinaryOp::Sub: res = l - r; break;
                        case ast::BinaryOp::Mul: res = l * r; break;
                        case ast::BinaryOp::Div: res = l / (r ? r : 1); break;
                        case ast::BinaryOp::Mod: res = l % (r ? r : 1); break;
                        case ast::BinaryOp::Eq: res = (l == r) ? 1 : 0; break;
                        case ast::BinaryOp::Ne: res = (l != r) ? 1 : 0; break;
                        case ast::BinaryOp::Lt: res = (l < r) ? 1 : 0; break;
                        case ast::BinaryOp::Gt: res = (l > r) ? 1 : 0; break;
                        case ast::BinaryOp::Le: res = (l <= r) ? 1 : 0; break;
                        case ast::BinaryOp::Ge: res = (l >= r) ? 1 : 0; break;
                        case ast::BinaryOp::And: res = (l && r) ? 1 : 0; break;
                        case ast::BinaryOp::Or: res = (l || r) ? 1 : 0; break;
                    }
                    emit(code_, OP_PUSH_INT, static_cast<int>(res));
                    return;
                }
                compile_expr(b->left.get());
                compile_expr(b->right.get());
                switch (b->op) {
                    case ast::BinaryOp::Add: emit(code_, OP_ADD); break;
                    case ast::BinaryOp::Sub: emit(code_, OP_SUB); break;
                    case ast::BinaryOp::Mul: emit(code_, OP_MUL); break;
                    case ast::BinaryOp::Div: emit(code_, OP_DIV); break;
                    case ast::BinaryOp::Mod: emit(code_, OP_DIV); break;
                    case ast::BinaryOp::Eq: emit(code_, OP_CMP_EQ); break;
                    case ast::BinaryOp::Ne: emit(code_, OP_CMP_EQ); emit(code_, OP_NOT); break;
                    case ast::BinaryOp::Lt: emit(code_, OP_CMP_LT); break;
                    case ast::BinaryOp::Gt: emit(code_, OP_CMP_GT); break;
                    case ast::BinaryOp::Le: emit(code_, OP_CMP_GT); emit(code_, OP_NOT); break;
                    case ast::BinaryOp::Ge: emit(code_, OP_CMP_LT); emit(code_, OP_NOT); break;
                    case ast::BinaryOp::And: emit(code_, OP_AND); break;
                    case ast::BinaryOp::Or: emit(code_, OP_OR); break;
                }
                break;
            }
            case ast::NodeKind::UnaryExpr: {
                auto* u = static_cast<ast::UnaryExprNode*>(node);
                compile_expr(u->operand.get());
                if (u->op == ast::UnaryOp::Neg) emit(code_, OP_NEG);
                else emit(code_, OP_NOT);
                break;
            }
            case ast::NodeKind::ArrayLit: {
                auto* a = static_cast<ast::ArrayLitNode*>(node);
                for (auto& el : a->elements) compile_expr(el.get());
                break;
            }
            case ast::NodeKind::MemberExpr: {
                auto* m = static_cast<ast::MemberExprNode*>(node);
                compile_expr(m->object.get());
                emit_string(code_, strings_, m->field);
                break;
            }
            case ast::NodeKind::IndexExpr: {
                auto* idx = static_cast<ast::IndexExprNode*>(node);
                compile_expr(idx->array.get());
                compile_expr(idx->index.get());
                break;
            }
            case ast::NodeKind::FuncCall: {
                auto* fc = static_cast<ast::FuncCallNode*>(node);
                if (optimize_scorch_) {
                    emit(code_, OP_FAST_MATH);
                }
                for (auto& arg : fc->args) compile_expr(arg.get());
                emit(code_, OP_CALL);
                emit_string(code_, strings_, fc->callee);
                emit(code_, OP_DUP);
                break;
            }
            default:
                break;
        }
    }

    void constant_fold_pass() {
        size_t instr_count = code_.size() / 4;
        std::vector<int> folded;
        for (size_t i = 0; i < instr_count; i++) {
            int op = code_[i * 4];
            int a1 = code_[i * 4 + 1];
            int a2 = code_[i * 4 + 2];
            int a3 = code_[i * 4 + 3];
            if (op == OP_ADD && i + 2 < instr_count &&
                code_[(i + 1) * 4] == OP_PUSH_INT && code_[(i + 2) * 4] == OP_PUSH_INT) {
                int v1 = code_[(i + 1) * 4 + 1];
                int v2 = code_[(i + 2) * 4 + 1];
                folded.push_back(OP_PUSH_INT);
                folded.push_back(v1 + v2);
                folded.push_back(0);
                folded.push_back(0);
                i += 2;
            } else if (op == OP_MUL && i + 2 < instr_count &&
                       code_[(i + 1) * 4] == OP_PUSH_INT && code_[(i + 2) * 4] == OP_PUSH_INT) {
                int v1 = code_[(i + 1) * 4 + 1];
                int v2 = code_[(i + 2) * 4 + 1];
                folded.push_back(OP_PUSH_INT);
                folded.push_back(v1 * v2);
                folded.push_back(0);
                folded.push_back(0);
                i += 2;
            } else {
                folded.push_back(op);
                folded.push_back(a1);
                folded.push_back(a2);
                folded.push_back(a3);
            }
        }
        code_ = folded;
    }
};

std::vector<int> compile(ast::ProgramNode* program) {
    if (!program) return {};
    JITCompiler compiler;
    return compiler.compile(program);
}

}
