#include "interpreter.h"
#include "../../frontend/ast/ast.h"

#include <iostream>
#include <stdexcept>
#include <sstream>
#include <cmath>
#include <algorithm>

namespace velzard {

static const char* BREAK_SIGNAL = "\x01BREAK\x01";
static const char* CONTINUE_SIGNAL = "\x01CONTINUE\x01";

static bool is_true(const Value& v) {
    switch (v.type) {
        case Value::Type::Int: return v.i != 0;
        case Value::Type::Float: return v.f != 0.0;
        case Value::Type::Bool: return v.b;
        case Value::Type::String: return !v.s.empty();
        case Value::Type::Char: return !v.s.empty();
        case Value::Type::Array: return !v.array.empty();
        case Value::Type::Object: return !v.object.empty();
        case Value::Type::Null: return false;
    }
    return false;
}

std::string Value::to_string() const {
    switch (type) {
        case Type::Int: return std::to_string(i);
        case Type::Float: {
            std::ostringstream os;
            os << f;
            return os.str();
        }
        case Type::Bool: return b ? "true" : "false";
        case Type::String: return s;
        case Type::Char: return s;
        case Type::Null: return "null";
        case Type::Array: {
            std::string r = "[";
            for (size_t k = 0; k < array.size(); k++) {
                if (k) r += ", ";
                r += array[k].to_string();
            }
            r += "]";
            return r;
        }
        case Type::Object: {
            std::string r = "{";
            bool first = true;
            for (const auto& kv : object) {
                if (!first) r += ", ";
                first = false;
                r += kv.first + ": " + kv.second.to_string();
            }
            r += "}";
            return r;
        }
    }
    return "null";
}

long long Value::as_int() const {
    switch (type) {
        case Type::Int: return i;
        case Type::Float: return static_cast<long long>(f);
        case Type::Bool: return b ? 1 : 0;
        case Type::Char: return static_cast<long long>(s.empty() ? 0 : s[0]);
        case Type::String: return static_cast<long long>(std::stoll(s));
        case Type::Null: return 0;
        default: throw std::runtime_error("[Velzard ERROR] Cannot convert value to int");
    }
}

double Value::as_float() const {
    switch (type) {
        case Type::Int: return static_cast<double>(i);
        case Type::Float: return f;
        case Type::Bool: return b ? 1.0 : 0.0;
        case Type::Char: return static_cast<double>(s.empty() ? 0 : s[0]);
        case Type::String: return std::stod(s);
        case Type::Null: return 0.0;
        default: throw std::runtime_error("[Velzard ERROR] Cannot convert value to float");
    }
}

bool Value::as_bool() const {
    switch (type) {
        case Type::Bool: return b;
        case Type::Int: return i != 0;
        case Type::Float: return f != 0.0;
        case Type::String: return !s.empty();
        case Type::Null: return false;
        default: return true;
    }
}

Interpreter::Interpreter() {
    push_scope();
}

void Interpreter::push_scope() {
    scopes_.emplace_back();
}

void Interpreter::pop_scope() {
    if (!scopes_.empty()) scopes_.pop_back();
}

Value* Interpreter::lookup(const std::string& name) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto f = it->find(name);
        if (f != it->end()) return &f->second;
    }
    return nullptr;
}

void Interpreter::declare(const std::string& name, Value v) {
    scopes_.back()[name] = v;
}

void Interpreter::assign(const std::string& name, Value v, bool is_thaw) {
    Value* existing = lookup(name);
    if (!existing) {
        declare(name, v);
        return;
    }
    if (existing->absolute) {
        throw std::runtime_error("[Velzard ERROR] Cannot reassign absolute variable '" + name + "'");
    }
    if (existing->frozen && !is_thaw) {
        throw std::runtime_error("[Velzard ERROR] Cannot reassign frozen variable '" + name + "'");
    }
    existing->type = v.type;
    existing->i = v.i;
    existing->f = v.f;
    existing->b = v.b;
    existing->s = v.s;
    existing->array = v.array;
    existing->object = v.object;
    existing->is_mutable = v.is_mutable;
    existing->preserved = v.preserved;
    existing->frozen = v.frozen;
    existing->absolute = v.absolute;
    existing->fixed = v.fixed;
    existing->readonly_collection = v.readonly_collection;
}

int Interpreter::eval(ast::ProgramNode* program) {
    if (!program) return 0;
    int result = 0;
    try {
        exec_stmts(program->statements);
    } catch (const Value& v) {
        result = static_cast<int>(v.as_int());
    }
    return result;
}

void Interpreter::exec_stmts(const std::vector<std::unique_ptr<ast::Node>>& stmts) {
    for (const auto& stmt : stmts) {
        eval_stmt(stmt.get());
    }
}

int Interpreter::eval_block(ast::BlockNode* block) {
    push_scope();
    int result = 0;
    try {
        for (const auto& stmt : block->statements) {
            result = eval_stmt(stmt.get());
        }
    } catch (const Value& v) {
        pop_scope();
        throw v;
    } catch (const std::runtime_error& e) {
        pop_scope();
        throw;
    }
    pop_scope();
    return result;
}

int Interpreter::eval_stmt(ast::Node* node) {
    switch (node->kind) {
        case ast::NodeKind::Block: {
            return eval_block(static_cast<ast::BlockNode*>(node));
        }
        case ast::NodeKind::VarDecl: {
            auto* n = static_cast<ast::VarDeclNode*>(node);
            Value v = eval_expr(n->initializer.get());
            v.is_mutable = n->is_mutable;
            if (!n->is_mutable) v.frozen = true;
            declare(n->name, v);
            return 0;
        }
        case ast::NodeKind::FreezeDecl: {
            auto* n = static_cast<ast::FreezeDeclNode*>(node);
            Value v = eval_expr(n->initializer.get());
            v.frozen = true;
            v.is_mutable = false;
            declare(n->name, v);
            return 0;
        }
        case ast::NodeKind::AbsoluteDecl: {
            auto* n = static_cast<ast::AbsoluteDeclNode*>(node);
            Value v = eval_expr(n->initializer.get());
            v.absolute = true;
            v.frozen = true;
            v.is_mutable = false;
            declare(n->name, v);
            return 0;
        }
        case ast::NodeKind::FrostStmt: {
            auto* n = static_cast<ast::FrostStmtNode*>(node);
            Value v = eval_expr(n->initializer.get());
            if (v.type != Value::Type::Array) {
                throw std::runtime_error("[Velzard ERROR] 'frost' requires an array/collection for '" + n->name + "'");
            }
            v.readonly_collection = true;
            v.is_mutable = false;
            declare(n->name, v);
            return 0;
        }
        case ast::NodeKind::ThawStmt: {
            auto* n = static_cast<ast::ThawStmtNode*>(node);
            Value* v = lookup(n->name);
            if (!v) throw std::runtime_error("[Velzard ERROR] Cannot thaw undefined variable '" + n->name + "'");
            if (v->absolute) {
                throw std::runtime_error("[Velzard ERROR] Cannot thaw absolute variable '" + n->name + "'");
            }
            v->frozen = false;
            v->is_mutable = true;
            return 0;
        }
        case ast::NodeKind::CrystalDecl: {
            auto* n = static_cast<ast::CrystalDeclNode*>(node);
            Value v;
            v.type = Value::Type::Object;
            for (size_t k = 0; k < n->field_names.size(); k++) {
                v.object[n->field_names[k]] = eval_expr(n->field_values[k].get());
            }
            v.fixed = true;
            v.frozen = true;
            v.is_mutable = false;
            declare(n->name, v);
            return 0;
        }
        case ast::NodeKind::PreserveStmt: {
            auto* n = static_cast<ast::PreserveStmtNode*>(node);
            Value* v = lookup(n->name);
            if (!v) throw std::runtime_error("[Velzard ERROR] Cannot preserve undefined variable '" + n->name + "'");
            v->preserved = true;
            return 0;
        }
        case ast::NodeKind::SuspendStmt: {
            auto* n = static_cast<ast::SuspendStmtNode*>(node);
            std::cout << "[Velzard] Suspended " << n->name << "\n";
            return 0;
        }
        case ast::NodeKind::FixationStmt: {
            auto* n = static_cast<ast::FixationStmtNode*>(node);
            Value* v = lookup(n->name);
            if (!v) throw std::runtime_error("[Velzard ERROR] Cannot fix undefined variable '" + n->name + "'");
            v->fixed = true;
            return 0;
        }
        case ast::NodeKind::StillBlock: {
            auto* n = static_cast<ast::StillBlockNode*>(node);
            return eval_block(n->body.get());
        }
        case ast::NodeKind::EternalBlock: {
            auto* n = static_cast<ast::EternalBlockNode*>(node);
            exec_stmts(n->body->statements);
            return 0;
        }
        case ast::NodeKind::Assign: {
            auto* n = static_cast<ast::AssignNode*>(node);
            Value v = eval_expr(n->value.get());
            if (n->target->kind == ast::NodeKind::Identifier) {
                auto* id = static_cast<ast::IdentifierNode*>(n->target.get());
                assign(id->name, v);
            } else if (n->target->kind == ast::NodeKind::MemberExpr) {
                auto* mem = static_cast<ast::MemberExprNode*>(n->target.get());
                if (mem->object->kind != ast::NodeKind::Identifier) {
                    throw std::runtime_error("[Velzard ERROR] Invalid member assignment target");
                }
                std::string objname = static_cast<ast::IdentifierNode*>(mem->object.get())->name;
                Value* obj = lookup(objname);
                if (!obj) throw std::runtime_error("[Velzard ERROR] Undefined object '" + objname + "'");
                if (obj->fixed) {
                    throw std::runtime_error("[Velzard ERROR] Cannot modify fixed (fixation) object field '" + mem->field + "'");
                }
                obj->object[mem->field] = v;
            } else {
                throw std::runtime_error("[Velzard ERROR] Invalid assignment target");
            }
            return 0;
        }
        case ast::NodeKind::IfStmt: {
            auto* n = static_cast<ast::IfStmtNode*>(node);
            if (is_true(eval_expr(n->condition.get()))) {
                return eval_block(n->then_block.get());
            }
            for (auto& ef : n->elifs) {
                if (is_true(eval_expr(ef.first.get()))) {
                    return eval_block(ef.second.get());
                }
            }
            if (n->else_block) return eval_block(n->else_block.get());
            return 0;
        }
        case ast::NodeKind::WhileStmt: {
            auto* n = static_cast<ast::WhileStmtNode*>(node);
            while (is_true(eval_expr(n->condition.get()))) {
                try {
                    exec_stmts(n->body->statements);
                } catch (const std::runtime_error& e) {
                    if (e.what() == std::string(BREAK_SIGNAL)) break;
                    if (e.what() == std::string(CONTINUE_SIGNAL)) continue;
                    throw;
                }
            }
            return 0;
        }
        case ast::NodeKind::ForStmt: {
            auto* n = static_cast<ast::ForStmtNode*>(node);
            Value iter = eval_expr(n->iterable.get());
            if (iter.type != Value::Type::Array) {
                throw std::runtime_error("[Velzard ERROR] 'for' requires an array iterable");
            }
            for (const auto& elem : iter.array) {
                Value copy = elem;
                copy.is_mutable = true;
                declare(n->var, copy);
                try {
                    exec_stmts(n->body->statements);
                } catch (const std::runtime_error& e) {
                    if (e.what() == std::string(BREAK_SIGNAL)) break;
                    if (e.what() == std::string(CONTINUE_SIGNAL)) continue;
                    throw;
                }
            }
            return 0;
        }
        case ast::NodeKind::ReturnStmt: {
            auto* n = static_cast<ast::ReturnStmtNode*>(node);
            Value v = n->value ? eval_expr(n->value.get()) : Value::make_null();
            throw v;
        }
        case ast::NodeKind::BreakStmt: {
            throw std::runtime_error(BREAK_SIGNAL);
        }
        case ast::NodeKind::ContinueStmt: {
            throw std::runtime_error(CONTINUE_SIGNAL);
        }
        case ast::NodeKind::FuncDef: {
            auto* n = static_cast<ast::FuncDefNode*>(node);
            if (n->kind == "func") {
                Value v;
                v.type = Value::Type::Object;
                std::string plist;
                for (size_t k = 0; k < n->params.size(); k++) {
                    if (k) plist += ",";
                    plist += n->params[k];
                }
                v.object["__params__"] = Value::make_string(plist);
                v.object["__body__"] = Value::make_int(static_cast<long long>(reinterpret_cast<intptr_t>(n->body.get())));
                v.object["__isclass__"] = Value::make_bool(false);
                declare(n->name, v);
            } else {
                Value v;
                v.type = Value::Type::Object;
                for (const auto& f : n->body->statements) {
                    if (f->kind == ast::NodeKind::VarDecl) {
                        auto* fd = static_cast<ast::VarDeclNode*>(f.get());
                        v.object[fd->name] = eval_expr(fd->initializer.get());
                    }
                }
                v.object["__isclass__"] = Value::make_bool(true);
                v.object["__kind__"] = Value::make_string(n->kind);
                declare(n->name, v);
            }
            return 0;
        }
        case ast::NodeKind::ExprStmt: {
            auto* n = static_cast<ast::ExprStmtNode*>(node);
            eval_expr(n->expression.get());
            return 0;
        }
        default:
            throw std::runtime_error("[Velzard ERROR] Unhandled statement node");
    }
}

Value Interpreter::eval_expr(ast::Node* node) {
    switch (node->kind) {
        case ast::NodeKind::Identifier: {
            auto* n = static_cast<ast::IdentifierNode*>(node);
            if (n->name == "true") return Value::make_bool(true);
            if (n->name == "false") return Value::make_bool(false);
            if (n->name == "null") return Value::make_null();
            Value* v = lookup(n->name);
            if (!v) throw std::runtime_error("[Velzard ERROR] Undefined variable '" + n->name + "'");
            return *v;
        }
        case ast::NodeKind::Literal: {
            auto* n = static_cast<ast::LiteralNode*>(node);
            switch (n->lit_kind) {
                case ast::LiteralKind::Int: return Value::make_int(std::stoll(n->value));
                case ast::LiteralKind::Float: return Value::make_float(std::stod(n->value));
                case ast::LiteralKind::Bool: return Value::make_bool(n->value == "true");
                case ast::LiteralKind::String: return Value::make_string(n->value);
                case ast::LiteralKind::Char: return Value::make_char(n->value.empty() ? 0 : n->value[0]);
            }
            return Value::make_null();
        }
        case ast::NodeKind::ArrayLit: {
            auto* n = static_cast<ast::ArrayLitNode*>(node);
            Value v;
            v.type = Value::Type::Array;
            for (auto& el : n->elements) {
                v.array.push_back(eval_expr(el.get()));
            }
            return v;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* n = static_cast<ast::UnaryExprNode*>(node);
            Value operand = eval_expr(n->operand.get());
            if (n->op == ast::UnaryOp::Neg) {
                if (operand.type == Value::Type::Float) return Value::make_float(-operand.f);
                return Value::make_int(-operand.as_int());
            } else {
                return Value::make_bool(!is_true(operand));
            }
        }
        case ast::NodeKind::BinaryExpr: {
            auto* n = static_cast<ast::BinaryExprNode*>(node);
            Value left = eval_expr(n->left.get());
            Value right = eval_expr(n->right.get());
            bool is_float = (left.type == Value::Type::Float || right.type == Value::Type::Float);
            switch (n->op) {
                case ast::BinaryOp::Add: {
                    if (left.type == Value::Type::String || right.type == Value::Type::String) {
                        return Value::make_string(left.to_string() + right.to_string());
                    }
                    if (is_float) return Value::make_float(left.as_float() + right.as_float());
                    return Value::make_int(left.as_int() + right.as_int());
                }
                case ast::BinaryOp::Sub:
                    if (is_float) return Value::make_float(left.as_float() - right.as_float());
                    return Value::make_int(left.as_int() - right.as_int());
                case ast::BinaryOp::Mul:
                    if (is_float) return Value::make_float(left.as_float() * right.as_float());
                    return Value::make_int(left.as_int() * right.as_int());
                case ast::BinaryOp::Div:
                    return Value::make_float(left.as_float() / right.as_float());
                case ast::BinaryOp::Mod:
                    return Value::make_int(left.as_int() % right.as_int());
                case ast::BinaryOp::Lt: return Value::make_bool(left.as_float() < right.as_float());
                case ast::BinaryOp::Gt: return Value::make_bool(left.as_float() > right.as_float());
                case ast::BinaryOp::Le: return Value::make_bool(left.as_float() <= right.as_float());
                case ast::BinaryOp::Ge: return Value::make_bool(left.as_float() >= right.as_float());
                case ast::BinaryOp::Eq: return Value::make_bool(left.to_string() == right.to_string());
                case ast::BinaryOp::Ne: return Value::make_bool(left.to_string() != right.to_string());
                case ast::BinaryOp::And: return Value::make_bool(is_true(left) && is_true(right));
                case ast::BinaryOp::Or: return Value::make_bool(is_true(left) || is_true(right));
            }
            return Value::make_null();
        }
        case ast::NodeKind::MemberExpr: {
            auto* n = static_cast<ast::MemberExprNode*>(node);
            Value obj = eval_expr(n->object.get());
            if (obj.type != Value::Type::Object) {
                throw std::runtime_error("[Velzard ERROR] Cannot access field '" + n->field + "' on non-object");
            }
            auto it = obj.object.find(n->field);
            if (it == obj.object.end()) {
                throw std::runtime_error("[Velzard ERROR] Unknown field '" + n->field + "'");
            }
            return it->second;
        }
        case ast::NodeKind::IndexExpr: {
            auto* n = static_cast<ast::IndexExprNode*>(node);
            Value arr = eval_expr(n->array.get());
            Value idx = eval_expr(n->index.get());
            if (arr.type != Value::Type::Array) {
                throw std::runtime_error("[Velzard ERROR] Cannot index a non-array value");
            }
            long long i = idx.as_int();
            if (i < 0 || i >= static_cast<long long>(arr.array.size())) {
                throw std::runtime_error("[Velzard ERROR] Index out of bounds");
            }
            return arr.array[static_cast<size_t>(i)];
        }
        case ast::NodeKind::FuncCall: {
            auto* n = static_cast<ast::FuncCallNode*>(node);
            if (n->callee == "print") {
                for (size_t k = 0; k < n->args.size(); k++) {
                    if (k) std::cout << " ";
                    std::cout << eval_expr(n->args[k].get()).to_string();
                }
                std::cout << "\n";
                return Value::make_null();
            }
            std::vector<Value> args;
            for (auto& a : n->args) args.push_back(eval_expr(a.get()));
            if (lookup(n->callee)) return call_function(n->callee, args);
            throw std::runtime_error("[Velzard ERROR] Undefined function '" + n->callee + "'");
        }
        default:
            throw std::runtime_error("[Velzard ERROR] Unhandled expression node");
    }
}

Value Interpreter::call_function(const std::string& name, const std::vector<Value>& args) {
    Value* fn = lookup(name);
    if (!fn) throw std::runtime_error("[Velzard ERROR] Undefined function '" + name + "'");
    if (fn->type != Value::Type::Object || fn->object.find("__body__") == fn->object.end()) {
        throw std::runtime_error("[Velzard ERROR] '" + name + "' is not callable");
    }
    ast::BlockNode* body = reinterpret_cast<ast::BlockNode*>(static_cast<intptr_t>(fn->object["__body__"].i));
    std::vector<std::string> params;
    const std::string& plist = fn->object["__params__"].s;
    std::stringstream ss(plist);
    std::string p;
    while (std::getline(ss, p, ',')) {
        if (!p.empty()) params.push_back(p);
    }
    push_scope();
    for (size_t k = 0; k < params.size(); k++) {
        Value v = (k < args.size()) ? args[k] : Value::make_null();
        v.is_mutable = true;
        declare(params[k], v);
    }
    Value result = Value::make_null();
    try {
        exec_stmts(body->statements);
    } catch (const Value& v) {
        result = v;
    }
    pop_scope();
    return result;
}

int eval(ast::ProgramNode* program) {
    Interpreter interp;
    return interp.eval(program);
}

}
