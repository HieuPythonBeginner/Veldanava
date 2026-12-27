#include "typechecker.h"
#include "ast/ast.h"
#include "../frontend/module/module_loader.h"
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>
#include <algorithm>
#include <iostream>

static bool is_int_zero_literal(const ast::Node* n) {
    if (n->kind != ast::NodeKind::Literal) return false;
    const auto* lit = static_cast<const ast::LiteralNode*>(n);
    return lit->kind == ast::LiteralKind::Int && lit->value == "0";
}

namespace typechecker {

static std::unordered_map<std::string, NativeFunctionInfo> g_native_registry;

void register_native_function(const std::string& name, const std::string& return_type, int min_args, bool variadic, bool accepts_any, const std::vector<std::string>& param_types) {
    g_native_registry[name] = {return_type, min_args, variadic, accepts_any, param_types};
}

bool is_native_registered(const std::string& name) {
    return g_native_registry.count(name) > 0;
}

static void push_scope(TypeContext& ctx) {
    ctx.variable_scopes.emplace_back();
    ctx.mutable_scopes.emplace_back();
    ctx.borrow_scopes.emplace_back();
}

static void pop_scope(TypeContext& ctx) {
    if (ctx.variable_scopes.size() > 1) {
        ctx.variable_scopes.pop_back();
        ctx.mutable_scopes.pop_back();
        ctx.borrow_scopes.pop_back();
    }
}

static std::string lookup_variable(const TypeContext& ctx, const std::string& name) {
    for (auto it = ctx.variable_scopes.rbegin(); it != ctx.variable_scopes.rend(); ++it) {
        auto var_it = it->find(name);
        if (var_it != it->end()) return var_it->second;
    }
    return {};
}

static bool is_enum_builtin(const std::string& name);

static void declare_variable(TypeContext& ctx, const std::string& name, const std::string& type, bool is_mutable) {
    if (ctx.variable_scopes.empty()) {
        ctx.variable_scopes.emplace_back();
        ctx.mutable_scopes.emplace_back();
        ctx.borrow_scopes.emplace_back();
    }
    ctx.variable_scopes.back()[name] = type;
    ctx.mutable_scopes.back()[name] = is_mutable;
}

static bool get_mutable(const TypeContext& ctx, const std::string& name) {
    for (auto it = ctx.mutable_scopes.rbegin(); it != ctx.mutable_scopes.rend(); ++it) {
        auto m_it = it->find(name);
        if (m_it != it->end()) return m_it->second;
    }
    return true;
}

static int get_borrow_count(const TypeContext& ctx, const std::string& name) {
    for (auto it = ctx.borrow_scopes.rbegin(); it != ctx.borrow_scopes.rend(); ++it) {
        auto b_it = it->find(name);
        if (b_it != it->end()) return b_it->second;
    }
    return 0;
}

static void set_borrow_count(TypeContext& ctx, const std::string& name, int count) {
    if (ctx.borrow_scopes.empty()) {
        ctx.borrow_scopes.emplace_back();
    }
    ctx.borrow_scopes.back()[name] = count;
}

static bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

static bool is_pointer_type(const std::string& type) {
    return starts_with(type, "spatial_link_core_to ");
}

static bool is_reference_type(const std::string& type) {
    return starts_with(type, "bond ");
}

static std::string pointee_type(const std::string& type) {
    if (is_pointer_type(type) || is_reference_type(type)) {
        return type.substr(is_pointer_type(type) ? 21 : 5);
    }
    return "";
}

static std::string base_type(const std::string& type) {
    std::string current = type;
    while (is_pointer_type(current) || is_reference_type(current)) {
        current = pointee_type(current);
    }
    return current;
}

static bool is_primitive_type(const std::string& type) {
    return type == "origin_integer32" || type == "origin_integer64" || type == "origin_unsigned32" || type == "origin_unsigned64" ||
           type == "astral_float32" || type == "astral_float64" || type == "judgment" || type == "inscription" ||
           type == "rune" || type == "nihility";
}

static bool is_numeric_type(const std::string& type) {
    return type == "origin_integer32" || type == "origin_integer64" || type == "origin_unsigned32" || type == "origin_unsigned64" ||
           type == "astral_float32" || type == "astral_float64";
}


// ---- Kiểu generic & wildcard -------------------------------------------------
// Tên nội bộ: "Option<T>", "Result<T,E>", "array[T]". "?" là kiểu chưa suy ra
// được (vd. none() không biết T); "?" tương thích với mọi kiểu.
static std::string type_ctor(const std::string& type) {
    size_t lt = type.find('<');
    if (type.compare(0, 6, "array[") == 0) return "array";
    if (lt == std::string::npos) return "";
    return type.substr(0, lt);
}

static std::vector<std::string> type_args(const std::string& type) {
    std::vector<std::string> out;
    size_t open = type.find_first_of("<[");
    if (open == std::string::npos || type.back() != '>' && type.back() != ']') return out;
    std::string inner = type.substr(open + 1, type.size() - open - 2);
    int depth = 0;
    std::string cur;
    for (char c : inner) {
        if (c == '<' || c == '[') depth++;
        if (c == '>' || c == ']') depth--;
        if (c == ',' && depth == 0) { out.push_back(cur); cur.clear(); continue; }
        cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

static bool is_known_type(const TypeContext& ctx, const std::string& type) {
    if (is_primitive_type(type)) return true;
    if (type == "heap") return true;  // con trỏ heap (genesis_memory / bare_genesis)
    if (ctx.class_names.find(type) != ctx.class_names.end()) return true;
    if (is_pointer_type(type) || is_reference_type(type)) {
        return is_known_type(ctx, pointee_type(type));
    }
    // Mảng: array[T] với T là kiểu hợp lệ (cú pháp nguồn: T[]).
    if (type.size() > 7 && type.compare(0, 6, "array[") == 0 && type.back() == ']') {
        return is_known_type(ctx, type.substr(6, type.size() - 7));
    }
    // Option<T>, Result<T,E>
    std::string ctor = type_ctor(type);
    if (ctor == "uncertainty" || ctor == "causality") {
        for (const auto& a : type_args(type)) {
            if (!is_known_type(ctx, a)) return false;
        }
        return true;
    }
    return false;
}

static bool is_compatible(const std::string& expected, const std::string& actual) {
    if (expected == actual) return true;
    if (expected.empty() || actual == "nihility") return true;
    if (expected == "?" || actual == "?") return true;
    {
        std::string ec = type_ctor(expected), ac = type_ctor(actual);
        if (!ec.empty() && ec == ac) {
            auto ea = type_args(expected), aa = type_args(actual);
            if (ea.size() != aa.size()) return false;
            for (size_t i = 0; i < ea.size(); i++) {
                if (!is_compatible(ea[i], aa[i])) return false;
            }
            return true;
        }
    }
    // Tham số kiểu "array" (builtin len) nhận mọi mảng array[T].
    if (expected == "array" && actual.compare(0, 6, "array[") == 0) return true;
    if (is_numeric_type(expected) && is_numeric_type(actual)) return true;
    if (is_reference_type(expected) && is_pointer_type(actual) && pointee_type(expected) == pointee_type(actual)) return true;
    // Encoded string: i32 value holding a string-pool index can be assigned to a string variable.
    // The string module functions (str_concat, substr, read_line, etc.) return i32 with the
    // high bit set (>= 1000) indicating it's a string reference. Let users write
    // `establish inscription s = read_line()` instead of forcing `establish origin_integer32 s = read_line()`.
    if (expected == "inscription" && actual == "origin_integer32") return true;
    return false;
}

static std::string method_key(const std::string& class_name, const std::string& method_name) {
    return class_name + "<->" + method_name;
}

// Phạm vi truy cập: Genesis_Imperium = private (chỉ trong class sở hữu);
// Celestial_Innheritance = protected (trong class sở hữu hoặc cùng realm); Omniversal_Providence = public.
static bool member_access_ok(const TypeContext& ctx, ast::Visibility vis, const std::string& owner, const std::string& owner_realm) {
    if (vis == ast::Visibility::Private) return ctx.current_class == owner;
    if (vis == ast::Visibility::Protected) return ctx.current_class == owner || ctx.current_realm == owner_realm;
    return true;
}

// Hàm, genus, composaggregate cấp cao nhất: không kiểm phạm vi (quyết định người dùng).
static std::string vis_label(ast::Visibility vis) {
    return vis == ast::Visibility::Private ? "Genesis_Imperium (private)" : "Celestial_Innheritance (protected)";
}

static std::string realm_of_class(const TypeContext& ctx, const std::string& cls) {
    auto it = ctx.class_realm.find(cls);
    return it == ctx.class_realm.end() ? std::string() : it->second;
}

static std::string format_error(const std::string& msg, ast::Node* node);

static void collect_class_body(TypeContext& ctx, const std::string& class_name, ast::Node* body) {
    if (!body || body->kind != ast::NodeKind::Block) return;
    auto* block = static_cast<ast::BlockNode*>(body);
    for (auto& stmt : block->statements) {
        if (stmt->kind == ast::NodeKind::VarDecl) {
            auto* decl = static_cast<ast::VarDeclNode*>(stmt.get());
            std::string field_type = decl->type.empty() ? "origin_integer32" : decl->type;
            ctx.class_field_order[class_name].push_back({decl->name, field_type});
            ctx.class_fields[class_name + "." + decl->name] = field_type;
            ctx.member_vis[class_name + "." + decl->name] = decl->visibility;
        } else if (stmt->kind == ast::NodeKind::FuncDef) {
            // `invoke name(...)` inside a class body is parsed into a
            // FuncDefNode (see Parser::genesis_declaration). It is NOT a
            // GenesisDeclNode — casting it to one is UB and made
            // decl->kind read the function's *name* instead of "func",
            // so methods were never registered into class_methods.
            auto* fn = static_cast<ast::FuncDefNode*>(stmt.get());
            FunctionInfo info;
            info.params = fn->params;
            info.return_type = fn->return_type.empty() ? "origin_integer32" : fn->return_type;
            ctx.class_methods[class_name][fn->name] = info;
            ctx.member_vis[class_name + "." + fn->name] = fn->visibility;
            if (fn->params.empty() || fn->params[0].first != "self") {
                ctx.errors.push_back(format_error("method '" + fn->name + "' of class '" + class_name + "' must take 'self' as its first parameter", fn));
            }
        } else if (stmt->kind == ast::NodeKind::GenesisDecl) {
            auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
            if (decl->kind == "invoke") {
                FunctionInfo info;
                info.params = decl->params;
                info.return_type = decl->return_type.empty() ? "origin_integer32" : decl->return_type;
                ctx.class_methods[class_name][decl->name] = info;
                ctx.member_vis[class_name + "." + decl->name] = decl->visibility;
                if (decl->params.empty() || decl->params[0].first != "self") {
                    ctx.errors.push_back(format_error("method '" + decl->name + "' of class '" + class_name + "' must take 'self' as its first parameter", decl));
                }
            }
        }
    }
}

static void collect_declarations(ast::ProgramNode* program, TypeContext& ctx) {
    if (!program) return;
    for (auto& stmt : program->statements) {
        if (stmt->kind == ast::NodeKind::GenesisDecl) {
            auto* decl = static_cast<ast::GenesisDeclNode*>(stmt.get());
            if (decl->kind == "invoke") {
                FunctionInfo info;
                info.params = decl->params;
                info.return_type = decl->return_type.empty() ? "origin_integer32" : decl->return_type;
                info.line = decl->line;
                info.col = decl->col;
                info.visibility = decl->visibility;
                ctx.functions[decl->name].push_back(info);
            } else if (decl->kind == "genus" || decl->kind == "composaggregate") {
                ctx.class_names.insert(decl->name);
                ctx.class_realm[decl->name] = "";
                collect_class_body(ctx, decl->name, decl->body.get());
            }
        } else if (stmt->kind == ast::NodeKind::FuncDef) {
            auto* func = static_cast<ast::FuncDefNode*>(stmt.get());
            FunctionInfo info;
            info.params = func->params;
            info.return_type = func->return_type.empty() ? "origin_integer32" : func->return_type;
            info.line = func->line;
            info.col = func->col;
            info.visibility = func->visibility;
            ctx.functions[func->name].push_back(info);
        } else if (stmt->kind == ast::NodeKind::NamespaceDecl) {
            auto* ns = static_cast<ast::NamespaceDeclNode*>(stmt.get());
            for (auto& child : ns->body) {
                if (child->kind == ast::NodeKind::FuncDef) {
                    auto* func = static_cast<ast::FuncDefNode*>(child.get());
                    FunctionInfo info;
                    info.params = func->params;
                    info.return_type = func->return_type.empty() ? "origin_integer32" : func->return_type;
                    info.line = func->line;
                    info.col = func->col;
                    info.visibility = func->visibility;
                    info.realm = ns->name;
                    ctx.functions[ns->name + "<->" + func->name].push_back(info);
                    if (func->is_exported) {
                        ctx.functions[func->name].push_back(info);
                    }
                }
            }
        }
    }
}

static std::string format_error(const std::string& msg, ast::Node* node) {
    if (node && node->line > 0 && node->col > 0) {
        return "line " + std::to_string(node->line) + ":" + std::to_string(node->col) + " " + msg;
    }
    return msg;
}

// Tên biến/tham số không được trùng builtin (hàm dựng sẵn VM/native hoặc Option/Result).
// Lý do: `f(x)` và `f` cùng tên gây nhầm lẫn giữa lời gọi builtin và biến.
static void check_var_name(TypeContext& ctx, const std::string& name, ast::Node* site) {
    if (g_native_registry.count(name) || is_enum_builtin(name)) {
        ctx.errors.push_back(format_error("tên '" + name + "' trùng hàm dựng sẵn (builtin), không dùng làm tên biến hoặc tham số", site));
    }
}

static std::string infer_type(ast::Node* node, TypeContext& ctx);
// Lấy kiểu giá trị bên trong của uncertainty<T> (existent) hoặc causality<T,E> (fulfilled -> T, breached -> E).
static std::string recognition_payload_type(const std::string& subject, const std::string& ctor) {
    auto lt = subject.find('<');
    if (lt == std::string::npos || subject.back() != '>') return "";
    std::string head = subject.substr(0, lt);
    std::string body = subject.substr(lt + 1, subject.size() - lt - 2);
    // Tách theo dấu phẩy ở cấp ngoài cùng (causality có hai tham số).
    std::vector<std::string> parts;
    int depth = 0; std::string cur;
    for (char c : body) {
        if (c == '<') depth++;
        if (c == '>') depth--;
        if (c == ',' && depth == 0) { parts.push_back(cur); cur.clear(); }
        else cur += c;
    }
    parts.push_back(cur);
    if (head == "uncertainty" && ctor == "existent" && parts.size() == 1) return parts[0];
    if (head == "causality" && parts.size() == 2) {
        if (ctor == "fulfilled") return parts[0];
        if (ctor == "breached") return parts[1];
    }
    return "";
}


// ---- FFI: chữ ký của `extern func` ------------------------------------------
// Chỉ hỗ trợ kiểu nguyên (đi qua thanh ghi integer của C ABI), tối đa 6 tham số.
static bool is_ffi_integer_type(const std::string& t) {
    return t == "origin_integer32" || t == "origin_integer64" || t == "origin_unsigned32" || t == "origin_unsigned64" || t == "judgment";
}

static void check_extern_signature(ast::FuncDefNode* func, TypeContext& ctx) {
    if (func->body) {
        ctx.errors.push_back(format_error("extern func '" + func->name + "' must not have a body", func));
    }
    if (func->params.size() > 6) {
        ctx.errors.push_back(format_error("extern func '" + func->name + "': at most 6 parameters are supported", func));
    }
    for (const auto& [pname, ptype] : func->params) {
        if (!is_ffi_integer_type(ptype)) {
            ctx.errors.push_back(format_error("extern func '" + func->name + "': parameter '" + pname +
                "' has type " + ptype + "; FFI supports only origin_integer32, origin_integer64, origin_unsigned32, origin_unsigned64, bool", func));
        }
    }
    const std::string& rt = func->return_type;
    if (!rt.empty() && rt != "nihility" && !is_ffi_integer_type(rt)) {
        ctx.errors.push_back(format_error("extern func '" + func->name + "': return type " + rt +
            " is not supported by FFI", func));
    }
}

// ---- Builtin Option / Result / bộ nhớ ----------------------------------------
static bool is_enum_builtin(const std::string& name) {
    return name == "existent" || name == "void" || name == "has_essence" || name == "is_void" ||
           name == "unseal" || name == "fallback_extract" || name == "fulfilled" || name == "breached" ||
           name == "is_sanctioned" || name == "is_breached" || name == "unseal_virtue" || name == "unseal_error";
}

// Suy kiểu trả về của builtin Option/Result theo kiểu đối số. Trả "?" khi không suy được.
static std::string type_enum_builtin(ast::FuncCallNode* call, TypeContext& ctx) {
    const std::string& name = call->name;
    size_t n = call->args.size();
    auto arity = [&](size_t want) {
        if (n != want) {
            ctx.errors.push_back(format_error("Builtin '" + name + "' expects " + std::to_string(want) +
                " argument(s), got " + std::to_string(n), call));
            return false;
        }
        return true;
    };
    auto arg = [&](size_t i) { return infer_type(call->args[i].get(), ctx); };
    auto expect_ctor = [&](const std::string& t, const char* ctor) {
        if (t == "?" || type_ctor(t) == ctor) return true;
        ctx.errors.push_back(format_error("Builtin '" + name + "' expects " + ctor + "<...>, got " + t, call));
        return false;
    };

    if (name == "existent") { if (!arity(1)) return "uncertainty<?>"; return "uncertainty<" + arg(0) + ">"; }
    if (name == "void") { arity(0); return "uncertainty<?>"; }
    if (name == "fulfilled")   { if (!arity(1)) return "causality<?,?>"; return "causality<" + arg(0) + ",?>"; }
    if (name == "breached")  { if (!arity(1)) return "causality<?,?>"; return "causality<?," + arg(0) + ">"; }
    if (name == "has_essence" || name == "is_void") {
        if (arity(1)) expect_ctor(arg(0), "uncertainty");
        return "judgment";
    }
    if (name == "is_sanctioned" || name == "is_breached") {
        if (arity(1)) expect_ctor(arg(0), "causality");
        return "judgment";
    }
    if (name == "unseal" || name == "fallback_extract") {
        size_t want = name == "unseal" ? 1 : 2;
        if (!arity(want)) return "?";
        std::string t = arg(0);
        if (!expect_ctor(t, "uncertainty")) return "?";
        std::string inner = t == "?" ? "?" : type_args(t)[0];
        if (want == 2) {
            std::string def = arg(1);
            if (!is_compatible(inner, def)) {
                ctx.errors.push_back(format_error("unwrap_or default has type " + def + ", expected " + inner, call));
            }
        }
        return inner;
    }
    if (name == "unseal_virtue" || name == "unseal_error") {
        if (!arity(1)) return "?";
        std::string t = arg(0);
        if (!expect_ctor(t, "causality")) return "?";
        if (t == "?") return "?";
        auto parts = type_args(t);
        return name == "unseal_virtue" ? parts[0] : parts[1];
    }
    return "?";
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

static const FunctionInfo* resolve_overload(TypeContext& ctx, const std::string& name, const std::vector<std::unique_ptr<ast::Node>>& args) {
    auto func_it = ctx.functions.find(name);
    if (func_it == ctx.functions.end()) return nullptr;
    const std::vector<FunctionInfo>& overloads = func_it->second;
    const FunctionInfo* best = nullptr;
    int best_score = -1;
    for (const auto& fn : overloads) {
        if (static_cast<int>(fn.params.size()) != static_cast<int>(args.size())) continue;
        int score = 0;
        bool ok = true;
        for (size_t i = 0; i < args.size() && i < fn.params.size(); i++) {
            std::string actual = infer_type(args[i].get(), ctx);
            std::string expected = fn.params[i].second;
            if (expected == actual) score += 2;
            else if (is_compatible(expected, actual)) score += 1;
            else { ok = false; break; }
        }
        if (ok && score > best_score) {
            best_score = score;
            best = &fn;
        }
    }
    return best;
}

// Thông báo khi không có overload khớp: phân biệt sai số lượng và sai kiểu đối số.
static std::string overload_mismatch_message(TypeContext& ctx, const std::string& resolved_name,
                                             const std::string& display_name,
                                             const std::vector<std::unique_ptr<ast::Node>>& args) {
    auto func_it = ctx.functions.find(resolved_name);
    const std::vector<FunctionInfo>& overloads = func_it->second;
    const std::string n = std::to_string(args.size());
    const FunctionInfo* same_arity = nullptr;
    for (const auto& fn : overloads) {
        if (fn.params.size() == args.size()) { same_arity = &fn; break; }
    }
    if (!same_arity) {
        return "Function '" + display_name + "' has no overload taking " + n + " argument(s)";
    }
    for (size_t i = 0; i < args.size(); i++) {
        std::string actual = infer_type(args[i].get(), ctx);
        std::string expected = same_arity->params[i].second;
        if (!is_compatible(expected, actual)) {
            return "Function '" + display_name + "': argument " + std::to_string(i + 1) +
                   " has type '" + actual + "', expected '" + expected + "'";
        }
    }
    return "Function '" + display_name + "' has no matching overload for " + n + " argument(s)";
}

static std::string operator_sanction_name(ast::BinaryOp op) {
    switch (op) {
        case ast::BinaryOp::Add: return "unification";
        case ast::BinaryOp::Sub: return "separation";
        case ast::BinaryOp::Mul: return "amplification";
        case ast::BinaryOp::Div: return "fragmentation";
        case ast::BinaryOp::Mod: return "modulusesidue";
        case ast::BinaryOp::BitAnd: return "metatron_and";
        case ast::BinaryOp::BitOr: return "uriel_or";
        case ast::BinaryOp::BitXor: return "sariel_xor";
        case ast::BinaryOp::Shl: return "celestial_shift";
        case ast::BinaryOp::Shr: return "inverse_shift";
        case ast::BinaryOp::AddAssign: return "unification";
        case ast::BinaryOp::SubAssign: return "separation";
        case ast::BinaryOp::MulAssign: return "amplification";
        case ast::BinaryOp::DivAssign: return "fragmentation";
        case ast::BinaryOp::ModAssign: return "modulusesidue";
        default: return "";
    }
}

static void validate_expression(ast::Node* node, TypeContext& ctx) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::BinaryExpr: {
            auto* bin = static_cast<ast::BinaryExprNode*>(node);
            validate_expression(bin->left.get(), ctx);
            validate_expression(bin->right.get(), ctx);
            std::string sanction = operator_sanction_name(bin->op);
            if (!sanction.empty() && !ctx.ops_all &&
                ctx.operators.find(sanction) == ctx.operators.end()) {
                ctx.errors.push_back(format_error("Operator not sanctioned: " + sanction, bin));
            }
             if (bin->op == ast::BinaryOp::Assign) {
                 std::string left_type = infer_type(bin->left.get(), ctx);
                 std::string right_type = infer_type(bin->right.get(), ctx);
                 if (!is_compatible(left_type, right_type)) {
                     ctx.errors.push_back(format_error("Type mismatch: cannot assign " + right_type + " to " + left_type, bin));
                 }
            } else {
                (void)infer_type(bin, ctx);
            }
            break;
        }
        case ast::NodeKind::UnaryExpr: {
            auto* unary = static_cast<ast::UnaryExprNode*>(node);
             validate_expression(unary->operand.get(), ctx);
             if (unary->op == ast::UnaryOp::AddressOf && !is_lvalue(unary->operand.get())) {
                 ctx.errors.push_back(format_error("Address-of requires an lvalue", unary));
             }
             if (unary->op == ast::UnaryOp::Deref) {
                 std::string operand_type = infer_type(unary->operand.get(), ctx);
                 if (!is_pointer_type(operand_type) && !is_reference_type(operand_type)) {
                     ctx.errors.push_back(format_error("Deref requires pointer or reference, got " + operand_type, unary));
                 }
             }
            break;
        }
        case ast::NodeKind::MemberExpr: {
            auto* member = static_cast<ast::MemberExprNode*>(node);
            validate_expression(member->object.get(), ctx);
            (void)infer_type(member, ctx);
            break;
        }
        case ast::NodeKind::FuncCall: {
            auto* call = static_cast<ast::FuncCallNode*>(node);
            // ns<->f(...) với realm trong cùng file: 'ns' là tên realm, không phải biến nên không kiểm tra như identifier.
            bool realm_call = false;
            if (call->receiver && call->receiver->kind == ast::NodeKind::Identifier) {
                auto* recv_id = static_cast<ast::IdentifierNode*>(call->receiver.get());
                realm_call = ctx.functions.count(recv_id->name + "<->" + call->name) > 0;
            }
            if (call->receiver && !realm_call) validate_expression(call->receiver.get(), ctx);
            for (auto& arg : call->args) validate_expression(arg.get(), ctx);
            (void)infer_type(call, ctx);
            break;
        }
        default:
            (void)infer_type(node, ctx);
            break;
    }
}

static std::string infer_type(ast::Node* node, TypeContext& ctx) {
    if (!node) return "nihility";
    switch (node->kind) {
        case ast::NodeKind::Literal: {
            auto* lit = static_cast<ast::LiteralNode*>(node);
            switch (lit->kind) {
                case ast::LiteralKind::Int: return "origin_integer32";
                case ast::LiteralKind::Bool: return "judgment";
                case ast::LiteralKind::String: return "inscription";
                case ast::LiteralKind::Float: return "astral_float32";
                case ast::LiteralKind::Char: return "rune";
            }
            break;
        }
        case ast::NodeKind::Identifier: {
            auto* id = static_cast<ast::IdentifierNode*>(node);
            std::string type = lookup_variable(ctx, id->name);
            if (type.empty()) {
                if (ctx.imports.count(id->name)) {
                    return "module<" + id->name + ">";
                }
                ctx.errors.push_back(format_error("Unknown identifier '" + id->name + "'", id));
                return "nihility";
            }
            return type;
        }
        case ast::NodeKind::MemberExpr: {
            auto* member = static_cast<ast::MemberExprNode*>(node);
            if (member->object && member->object->kind == ast::NodeKind::Identifier) {
                auto* id = static_cast<ast::IdentifierNode*>(member->object.get());
                std::string qn = id->name + "<->" + member->field;
                auto fit = ctx.functions.find(qn);
                if (fit != ctx.functions.end() && !fit->second.empty()) {
                    member->field_type = fit->second.front().return_type;
                    member->field_index = -2;
                    return member->field_type;
                }
            }
            std::string object_type = infer_type(member->object.get(), ctx);
            std::string base = base_type(object_type);
             auto field_it = ctx.class_fields.find(base + "." + member->field);
             if (field_it == ctx.class_fields.end()) {
                 ctx.errors.push_back(format_error("Unknown field '" + member->field + "' on type " + base, member));
                 return "nihility";
             }
             {
                 auto mv = ctx.member_vis.find(base + "." + member->field);
                 if (mv != ctx.member_vis.end() && !member_access_ok(ctx, mv->second, base, realm_of_class(ctx, base))) {
                     ctx.errors.push_back(format_error("Field '" + member->field + "' of '" + base + "' is " + vis_label(mv->second) + ": không truy cập được từ đây", member));
                 }
             }
            member->field_type = field_it->second;
            int index = 0;
            auto order_it = ctx.class_field_order.find(base);
            if (order_it != ctx.class_field_order.end()) {
                for (const auto& [name, type] : order_it->second) {
                    if (name == member->field) {
                        member->field_index = index;
                        break;
                    }
                    index++;
                }
            }
            return member->field_type;
        }
        case ast::NodeKind::ArrayLit: {
            auto* arr = static_cast<ast::ArrayLitNode*>(node);
            if (!arr->elements.empty()) {
                std::string elem_type = infer_type(arr->elements[0].get(), ctx);
                arr->element_type = elem_type;
                for (size_t i = 1; i < arr->elements.size(); i++) {
                    std::string other = infer_type(arr->elements[i].get(), ctx);
                    if (!is_compatible(elem_type, other)) {
                        ctx.errors.push_back(format_error("Array element type mismatch: expected " + elem_type + ", got " + other, arr));
                    }
                }
                return "array[" + elem_type + "]";
            }
            return "array[origin_integer32]";
        }
        case ast::NodeKind::IndexExpr: {
            auto* idx = static_cast<ast::IndexExprNode*>(node);
            std::string object_type = infer_type(idx->object.get(), ctx);
            std::string base = base_type(object_type);
            if (!starts_with(base, "array[")) {
                ctx.errors.push_back(format_error("Index expression requires array type, got " + object_type, idx));
                return "nihility";
            }
            std::string elem_type = base.substr(6, base.size() - 7);
            std::string index_type = infer_type(idx->index.get(), ctx);
            if (!is_compatible("origin_integer32", index_type)) {
                ctx.errors.push_back(format_error("Array index must be origin_integer32, got " + index_type, idx));
            }
            idx->result_type = elem_type;
            return elem_type;
        }
        case ast::NodeKind::FormatString: {
            return "inscription";
        }
        case ast::NodeKind::UnaryExpr: {
            auto* unary = static_cast<ast::UnaryExprNode*>(node);
            if (unary->op == ast::UnaryOp::AddressOf) {
                std::string operand_type = infer_type(unary->operand.get(), ctx);
                return "spatial_link_core_to " + operand_type;
            }
            if (unary->op == ast::UnaryOp::Deref) {
                std::string operand_type = infer_type(unary->operand.get(), ctx);
                if (is_pointer_type(operand_type) || is_reference_type(operand_type)) {
                    return pointee_type(operand_type);
                }
                ctx.errors.push_back("Deref requires pointer or reference, got " + operand_type);
                return "nihility";
            }
            if (unary->op == ast::UnaryOp::Neg ||
                unary->op == ast::UnaryOp::BitNot ||
                unary->op == ast::UnaryOp::Inc ||
                unary->op == ast::UnaryOp::Dec) {
                std::string operand_type = infer_type(unary->operand.get(), ctx);
                if (!is_numeric_type(operand_type)) {
                    ctx.errors.push_back("Unary operator requires numeric type, got " + operand_type);
                }
                return operand_type;
            }
            if (unary->op == ast::UnaryOp::Not) {
                std::string operand_type = infer_type(unary->operand.get(), ctx);
                if (operand_type != "judgment") {
                    ctx.errors.push_back("Logical not requires bool, got " + operand_type);
                }
                return "judgment";
            }
            break;
        }
        case ast::NodeKind::BinaryExpr: {
            auto* bin = static_cast<ast::BinaryExprNode*>(node);
            if (bin->op == ast::BinaryOp::Assign) return infer_type(bin->right.get(), ctx);
            std::string left = infer_type(bin->left.get(), ctx);
            std::string right = infer_type(bin->right.get(), ctx);
             switch (bin->op) {
                 case ast::BinaryOp::Lt:
                 case ast::BinaryOp::Gt:
                 case ast::BinaryOp::Le:
                 case ast::BinaryOp::Ge:
                 case ast::BinaryOp::Eq:
                 case ast::BinaryOp::Ne:
                 case ast::BinaryOp::And:
                 case ast::BinaryOp::Or:
                     return "judgment";
                 case ast::BinaryOp::Add:
                     if (left == "inscription" || right == "inscription") return "inscription";
                     // Số học con trỏ: ptr ± int giữ kiểu con trỏ (đơn vị là phần tử).
                     if (is_pointer_type(left) && is_numeric_type(right)) return left;
                     if (is_numeric_type(left) && is_pointer_type(right)) return right;
                     if (is_numeric_type(left) && is_numeric_type(right)) return "origin_integer64";
                     return "origin_integer32";
                 case ast::BinaryOp::Sub:
                     if (is_pointer_type(left) && is_numeric_type(right)) return left;
                     if (is_numeric_type(left) && is_numeric_type(right)) return "origin_integer64";
                     return "origin_integer32";
                 case ast::BinaryOp::Mul:
                 case ast::BinaryOp::Div:
                 case ast::BinaryOp::Mod:
                     if (is_numeric_type(left) && is_numeric_type(right)) return "origin_integer64";
                     return "origin_integer32";
                 case ast::BinaryOp::BitAnd:
                 case ast::BinaryOp::BitOr:
                 case ast::BinaryOp::BitXor:
                 case ast::BinaryOp::Shl:
                 case ast::BinaryOp::Shr:
                     if (is_numeric_type(left) && is_numeric_type(right)) return "origin_integer64";
                     return "origin_integer32";
                 case ast::BinaryOp::AddAssign:
                 case ast::BinaryOp::SubAssign:
                 case ast::BinaryOp::MulAssign:
                 case ast::BinaryOp::DivAssign:
                 case ast::BinaryOp::ModAssign:
                     return infer_type(bin->right.get(), ctx);
                 default:
                     break;
             }
            break;
        }
        case ast::NodeKind::FuncCall: {
            auto* call = static_cast<ast::FuncCallNode*>(node);
             if (call->receiver) {
                 if (call->receiver->kind == ast::NodeKind::Identifier) {
                     auto* recv_id = static_cast<ast::IdentifierNode*>(call->receiver.get());
                     std::string qn = recv_id->name + "<->" + call->name;
                     auto fit = ctx.functions.find(qn);
                     if (fit != ctx.functions.end() && !fit->second.empty()) {
                         const FunctionInfo& fn = fit->second.front();
                         if (static_cast<int>(call->args.size()) != static_cast<int>(fn.params.size())) {
                             ctx.errors.push_back(format_error("Function '" + qn + "' expects " + std::to_string(fn.params.size()) + " argument(s), got " + std::to_string(call->args.size()), call));
                         } else {
                             for (size_t i = 0; i < call->args.size(); i++) {
                                 std::string arg_type = infer_type(call->args[i].get(), ctx);
                                 std::string expected = fn.params[i].second;
                                 if (!is_compatible(expected, arg_type)) {
                                     ctx.errors.push_back(format_error("Function '" + qn + "' argument " + std::to_string(i + 1) + " expects " + expected + ", got " + arg_type, call));
                                 }
                             }
                         }
                         return fn.return_type;
                     }
                 }
                 std::string receiver_type = infer_type(call->receiver.get(), ctx);
                 std::string base = base_type(receiver_type);
                 call->receiver_type = receiver_type;
                  auto class_it = ctx.class_methods.find(base);
                  if (class_it == ctx.class_methods.end()) {
                      ctx.errors.push_back(format_error("Method call on non-class type " + base, call));
                      return "nihility";
                  }
                  auto method_it = class_it->second.find(call->name);
                  if (method_it == class_it->second.end()) {
                      ctx.errors.push_back(format_error("Unknown method '" + call->name + "' on type " + base, call));
                      return "nihility";
                  }
                  {
                      auto mv = ctx.member_vis.find(base + "." + call->name);
                      if (mv != ctx.member_vis.end() && !member_access_ok(ctx, mv->second, base, realm_of_class(ctx, base))) {
                          ctx.errors.push_back(format_error("Method '" + call->name + "' of '" + base + "' is " + vis_label(mv->second) + ": không gọi được từ đây", call));
                      }
                  }
                  const FunctionInfo& method = method_it->second;
                  int expected_args = static_cast<int>(method.params.size()) - 1;
                  if (expected_args < 0) return method.return_type;  // đã báo lỗi thiếu self ở khai báo
                  if (expected_args < 0 || static_cast<int>(call->args.size()) != expected_args) {
                      ctx.errors.push_back(format_error("Method '" + call->name + "' expects " + std::to_string(expected_args) + " argument(s), got " + std::to_string(call->args.size()), call));
                      return method.return_type;
                  }
                  if (!method.params.empty() && !is_compatible(method.params[0].second, receiver_type)) {
                      ctx.errors.push_back(format_error("Method receiver type mismatch: expected " + method.params[0].second + ", got " + receiver_type, call));
                  }
                  for (size_t i = 0; i < call->args.size(); i++) {
                      std::string arg_type = infer_type(call->args[i].get(), ctx);
                      std::string expected = i + 1 < method.params.size() ? method.params[i + 1].second : "nihility";
                      if (!is_compatible(expected, arg_type)) {
                          ctx.errors.push_back(format_error("Method argument type mismatch: expected " + expected + ", got " + arg_type, call));
                      }
                  }
                  return method.return_type;
              }
              
             if (ctx.class_names.find(call->name) != ctx.class_names.end()) {
                auto order_it = ctx.class_field_order.find(call->name);
                size_t field_count = order_it == ctx.class_field_order.end() ? 0 : order_it->second.size();
                 if (call->args.size() > field_count) {
                     ctx.errors.push_back(format_error("Constructor '" + call->name + "' expects at most " + std::to_string(field_count) + " argument(s), got " + std::to_string(call->args.size()), call));
                 }
                 for (size_t i = 0; i < call->args.size() && i < field_count; i++) {
                     std::string expected = order_it->second[i].second;
                     std::string actual = infer_type(call->args[i].get(), ctx);
                     if (!is_compatible(expected, actual)) {
                         ctx.errors.push_back(format_error("Constructor argument type mismatch: expected " + expected + ", got " + actual, call));
                     }
                 }
                return call->name;
            }

               auto func_it = ctx.functions.find(call->name);
               std::string resolved_name = call->name;
               if (func_it == ctx.functions.end()) {
                   auto import_it = ctx.imports.find(call->name);
                   if (import_it != ctx.imports.end()) {
                       resolved_name = import_it->second;
                   }
               }
               if (ctx.functions.find(resolved_name) != ctx.functions.end()) {
                   const FunctionInfo* fn = resolve_overload(ctx, resolved_name, call->args);
                   if (!fn) {
                       ctx.errors.push_back(format_error(overload_mismatch_message(ctx, resolved_name, call->name, call->args), call));
                       return "origin_integer32";
                   }
                   for (size_t i = 0; i < call->args.size() && i < fn->params.size(); i++) {
                       std::string expected = fn->params[i].second;
                       std::string actual = infer_type(call->args[i].get(), ctx);
                       if (!is_compatible(expected, actual)) {
                           ctx.errors.push_back(format_error("Function argument type mismatch: expected " + expected + ", got " + actual, call));
                       }
                   }
                   return fn->return_type;
               }

             if (is_enum_builtin(call->name)) {
                 return type_enum_builtin(call, ctx);
             }

             auto native_it = ctx.native_functions.find(call->name);
             if (native_it != ctx.native_functions.end()) {
                 const NativeFunctionInfo& nf = native_it->second;
                  if (!nf.variadic && static_cast<int>(call->args.size()) != nf.min_args) {
                      ctx.errors.push_back(format_error("Native function '" + call->name + "' expects " + std::to_string(nf.min_args) + " argument(s), got " + std::to_string(call->args.size()), call));
                  } else if (nf.variadic && static_cast<int>(call->args.size()) < nf.min_args) {
                      ctx.errors.push_back(format_error("Native function '" + call->name + "' expects at least " + std::to_string(nf.min_args) + " argument(s), got " + std::to_string(call->args.size()), call));
                  } else if (nf.variadic && !nf.accepts_any && !nf.param_types.empty() &&
                             call->args.size() > nf.param_types.size()) {
                      ctx.errors.push_back(format_error("Native function '" + call->name + "' expects at most " + std::to_string(nf.param_types.size()) + " argument(s), got " + std::to_string(call->args.size()), call));
                  }
                  if (!nf.accepts_any && !nf.param_types.empty()) {
                      for (size_t i = 0; i < call->args.size() && i < nf.param_types.size(); i++) {
                          std::string actual = infer_type(call->args[i].get(), ctx);
                          std::string expected = nf.param_types[i];
                          // free(0): literal nguyên 0 là con trỏ null, primordial_release không làm gì (xem heap_ownership).
                          bool free_null = call->name == "primordial_release" && is_int_zero_literal(call->args[i].get());
                          if (!is_compatible(expected, actual) && !free_null) {
                              ctx.errors.push_back(format_error("Native function '" + call->name + "' argument " + std::to_string(i + 1) + " expects " + expected + ", got " + actual, call));
}
            }
        }
                  return nf.return_type;
              }
              
              ctx.errors.push_back(format_error("Unknown function '" + call->name + "'", call));
              return "nihility";
         }
        default:
            break;
    }
    return "nihility";
}

static void mark_mutation(ast::Node* node, TypeContext& ctx) {
    if (!node) return;
    if (node->kind == ast::NodeKind::Identifier) {
        auto* id = static_cast<ast::IdentifierNode*>(node);
        if (!get_mutable(ctx, id->name)) {
            ctx.errors.push_back(format_error("Cannot assign to const variable '" + id->name + "'", id));
        }
        if (get_borrow_count(ctx, id->name) > 0) {
            ctx.errors.push_back(format_error("Cannot assign to borrowed variable '" + id->name + "'", id));
        }
    } else if (node->kind == ast::NodeKind::UnaryExpr) {
        auto* unary = static_cast<ast::UnaryExprNode*>(node);
        if (unary->op != ast::UnaryOp::Deref) return;
        std::string ptr_type = infer_type(unary->operand.get(), ctx);
        if (is_reference_type(ptr_type)) {
            ctx.errors.push_back(format_error("Cannot assign through immutable reference", unary));
        }
    } else if (node->kind == ast::NodeKind::MemberExpr) {
        auto* member = static_cast<ast::MemberExprNode*>(node);
        if (member->object && member->object->kind == ast::NodeKind::Identifier) {
            auto* id = static_cast<ast::IdentifierNode*>(member->object.get());
            if (get_borrow_count(ctx, id->name) > 0) {
                ctx.errors.push_back(format_error("Cannot mutate borrowed object '" + id->name + "'", member));
            }
        }
    }
}

static void validate_statement(ast::Node* node, TypeContext& ctx) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::VarDecl: {
            auto* decl = static_cast<ast::VarDeclNode*>(node);
            std::string declared_type = decl->type;
            if (!declared_type.empty()) {
                if (!is_known_type(ctx, declared_type)) {
                    ctx.errors.push_back(format_error("Unknown type: " + declared_type, decl));
                }
            }
            std::string inferred_type = "nihility";
            if (decl->initializer) {
                validate_expression(decl->initializer.get(), ctx);
                inferred_type = infer_type(decl->initializer.get(), ctx);
            }
            if (declared_type.empty()) {
                declared_type = inferred_type;
            }
            if (!declared_type.empty() && !is_known_type(ctx, declared_type)) {
                ctx.errors.push_back(format_error("Unknown type: " + declared_type, decl));
            }
            if (decl->initializer && !is_compatible(declared_type, inferred_type)) {
                ctx.errors.push_back(format_error("Type mismatch: cannot assign " + inferred_type + " to " + declared_type, decl));
            }
            check_var_name(ctx, decl->name, decl);
            declare_variable(ctx, decl->name, declared_type, decl->is_mutable);
            break;
        }
         case ast::NodeKind::BinaryExpr: {
             auto* bin = static_cast<ast::BinaryExprNode*>(node);
             validate_expression(bin, ctx);
             if (bin->op == ast::BinaryOp::Assign ||
                 bin->op == ast::BinaryOp::AddAssign ||
                 bin->op == ast::BinaryOp::SubAssign ||
                 bin->op == ast::BinaryOp::MulAssign ||
                 bin->op == ast::BinaryOp::DivAssign ||
                 bin->op == ast::BinaryOp::ModAssign) {
                 mark_mutation(bin->left.get(), ctx);
             }
             break;
         }
        case ast::NodeKind::Block: {
            auto* block = static_cast<ast::BlockNode*>(node);
            push_scope(ctx);
            for (auto& stmt : block->statements) {
                validate_statement(stmt.get(), ctx);
            }
            pop_scope(ctx);
            break;
        }
        case ast::NodeKind::IfStmt: {
            auto* stmt = static_cast<ast::IfStmtNode*>(node);
            validate_expression(stmt->condition.get(), ctx);
            validate_statement(stmt->then_block.get(), ctx);
            for (auto& [cond, body] : stmt->elif_chain) {
                validate_expression(cond.get(), ctx);
                std::string elif_type = infer_type(cond.get(), ctx);
                if (elif_type != "judgment") {
                    ctx.errors.push_back(format_error("Elif condition must be bool, got " + elif_type, cond.get()));
                }
                validate_statement(body.get(), ctx);
            }
            if (stmt->else_block) {
                validate_statement(stmt->else_block.get(), ctx);
            }
            break;
        }
        case ast::NodeKind::WhileStmt: {
            auto* stmt = static_cast<ast::WhileStmtNode*>(node);
            validate_expression(stmt->condition.get(), ctx);
            validate_statement(stmt->body.get(), ctx);
            break;
        }
         case ast::NodeKind::ForStmt: {
             auto* stmt = static_cast<ast::ForStmtNode*>(node);
             validate_expression(stmt->bound.get(), ctx);
             push_scope(ctx);
             check_var_name(ctx, stmt->iterator, stmt);
             declare_variable(ctx, stmt->iterator, "origin_integer32", true);
             validate_statement(stmt->body.get(), ctx);
             pop_scope(ctx);
             break;
         }
          case ast::NodeKind::SwitchStmt: {
              auto* sw = static_cast<ast::SwitchStmtNode*>(node);
              validate_expression(sw->condition.get(), ctx);
              if (sw->is_recognition) {
                  // recognition: biến bind có kiểu lấy từ uncertainty<T> / causality<T,E>.
                  std::string subject = infer_type(sw->condition.get(), ctx);
                  for (auto& sw_case : sw->cases) {
                      push_scope(ctx);
                      if (!sw_case.is_default && !sw_case.recog_bind.empty()) {
                          std::string inner = recognition_payload_type(subject, sw_case.recog_ctor);
                          if (inner.empty()) {
                              ctx.errors.push_back(format_error("recognition: '" + sw_case.recog_ctor +
                                  "' không khớp với kiểu '" + subject + "'", sw));
                              inner = "?";
                          }
                          check_var_name(ctx, sw_case.recog_bind, sw);
                          declare_variable(ctx, sw_case.recog_bind, inner, true);
                      }
                      validate_statement(sw_case.body.get(), ctx);
                      pop_scope(ctx);
                  }
                  break;
              }
              for (auto& sw_case : sw->cases) {
                  if (sw_case.pattern) {
                      validate_expression(sw_case.pattern.get(), ctx);
                  }
                  validate_statement(sw_case.body.get(), ctx);
              }
              break;
          }
           case ast::NodeKind::FuncDef: {
               auto* func = static_cast<ast::FuncDefNode*>(node);
               if (func->is_extern) check_extern_signature(func, ctx);
               push_scope(ctx);
               ctx.current_function_return_type = func->return_type.empty() ? "origin_integer32" : func->return_type;
               for (const auto& [name, type] : func->params) {
                   if (!is_known_type(ctx, type)) {
                       ctx.errors.push_back(format_error("Unknown parameter type: " + type, func));
                   }
                   check_var_name(ctx, name, func);
                   declare_variable(ctx, name, type, true);
               }
               if (func->body) {
                   validate_statement(func->body.get(), ctx);
               }
               pop_scope(ctx);
               ctx.current_function_return_type.clear();
               break;
           }
           case ast::NodeKind::GenesisDecl: {
               auto* decl = static_cast<ast::GenesisDeclNode*>(node);
               if (decl->kind == "genus" || decl->kind == "composaggregate") {
                   ctx.current_class = decl->name;
                   if (decl->body && decl->body->kind == ast::NodeKind::Block) {
                       auto* block = static_cast<ast::BlockNode*>(decl->body.get());
                       for (auto& stmt : block->statements) {
                           if (stmt->kind == ast::NodeKind::FuncDef ||
                               (stmt->kind == ast::NodeKind::GenesisDecl && static_cast<ast::GenesisDeclNode*>(stmt.get())->kind == "invoke")) {
                                push_scope(ctx);
                                std::string method_return = "origin_integer32";
                                std::vector<std::pair<std::string, std::string>> params;
                                ast::Node* body = nullptr;
                                if (stmt->kind == ast::NodeKind::FuncDef) {
                                    auto* func = static_cast<ast::FuncDefNode*>(stmt.get());
                                    method_return = func->return_type.empty() ? "origin_integer32" : func->return_type;
                                    params = func->params;
                                    body = func->body.get();
                                } else {
                                    auto* func = static_cast<ast::GenesisDeclNode*>(stmt.get());
                                    method_return = func->return_type.empty() ? "origin_integer32" : func->return_type;
                                    params = func->params;
                                    body = func->body.get();
                                }
                                ctx.current_function_return_type = method_return;
                                for (const auto& [name, type] : params) {
                                    if (!is_known_type(ctx, type)) {
                                        ctx.errors.push_back(format_error("Unknown parameter type: " + type, stmt.get()));
                                    }
                                    check_var_name(ctx, name, stmt.get());
                                    declare_variable(ctx, name, type, true);
                                }
                                if (body) validate_statement(body, ctx);
                                pop_scope(ctx);
                                ctx.current_function_return_type.clear();
                           }
                       }
                   }
                   ctx.current_class.clear();
                   break;
               }
               if (decl->kind == "vessel_of_creation") {
                   // vessel_of_creation <kiểu> <tên> [= expr]: biến có thể gán lại.
                   std::string declared_type = decl->return_type;
                   std::string inferred_type = "nihility";
                   if (decl->body) {
                       validate_expression(decl->body.get(), ctx);
                       inferred_type = infer_type(decl->body.get(), ctx);
                   }
                   if (!declared_type.empty() && !is_known_type(ctx, declared_type)) {
                       ctx.errors.push_back(format_error("Unknown type: " + declared_type, decl));
                   }
                   if (declared_type.empty()) declared_type = inferred_type;
                   if (decl->body && !is_compatible(declared_type, inferred_type)) {
                       ctx.errors.push_back(format_error("Type mismatch: cannot assign " + inferred_type + " to " + declared_type, decl));
                   }
                   check_var_name(ctx, decl->name, decl);
                   declare_variable(ctx, decl->name, declared_type, true);
                   break;
               }
               if (decl->kind == "invoke") {
                   push_scope(ctx);
                   ctx.current_function_return_type = decl->return_type.empty() ? "origin_integer32" : decl->return_type;
                   for (const auto& [name, type] : decl->params) {
                       if (!is_known_type(ctx, type)) {
                           ctx.errors.push_back(format_error("Unknown parameter type: " + type, decl));
                       }
                       check_var_name(ctx, name, decl);
                       declare_variable(ctx, name, type, true);
                   }
                   if (decl->body) {
                       validate_statement(decl->body.get(), ctx);
                   }
                   pop_scope(ctx);
                   ctx.current_function_return_type.clear();
               }
               break;
           }
        case ast::NodeKind::ReturnStmt: {
            auto* ret = static_cast<ast::ReturnStmtNode*>(node);
            if (ret->value) {
                validate_expression(ret->value.get(), ctx);
            }
            if (!ctx.current_function_return_type.empty() && ctx.current_function_return_type != "nihility") {
                std::string ret_type = ret->value ? infer_type(ret->value.get(), ctx) : "nihility";
                if (!is_compatible(ctx.current_function_return_type, ret_type)) {
                    ctx.errors.push_back(format_error("Return type mismatch: expected " + ctx.current_function_return_type + ", got " + ret_type, ret));
                }
            }
            break;
        }
        case ast::NodeKind::ExprStmt:
            validate_statement(static_cast<ast::ExprStmtNode*>(node)->expression.get(), ctx);
            break;
        case ast::NodeKind::BreakStmt:
        case ast::NodeKind::ContinueStmt:
        case ast::NodeKind::InitializeHeavenStmt:
            break;
        case ast::NodeKind::SanctionBlock: {
            auto* san = static_cast<ast::SanctionBlockNode*>(node);
            for (const auto& op : san->operators) {
                ctx.operators.insert(op);
            }
            break;
        }
        case ast::NodeKind::IncorporateStmt:
        case ast::NodeKind::GenesisKeywordBlock:
            break;
        case ast::NodeKind::FormatString: {
            auto* fmt = static_cast<ast::FormatStringNode*>(node);
            for (auto& part : fmt->parts) {
                if (part.is_expr && part.expr) {
                    validate_expression(part.expr.get(), ctx);
                }
            }
            break;
        }
        case ast::NodeKind::ConstDecl: {
            auto* decl = static_cast<ast::VarDeclNode*>(node);
            if (decl->initializer) {
                validate_expression(decl->initializer.get(), ctx);
            }
            check_var_name(ctx, decl->name, decl);
            declare_variable(ctx, decl->name, decl->type.empty() ? "origin_integer32" : decl->type, false);
            break;
        }
        case ast::NodeKind::FuncCall:
        case ast::NodeKind::Identifier:
        case ast::NodeKind::MemberExpr:
        case ast::NodeKind::UnaryExpr:
            validate_expression(node, ctx);
            break;
        default:
            break;
    }
}

std::vector<std::string> type_check(ast::ProgramNode* program) {
    TypeContext ctx;
    ctx.native_functions = g_native_registry;
    ctx.ops_all = program->ops_granted;
    push_scope(ctx);
    collect_declarations(program, ctx);
    for (auto& stmt : program->statements) {
        if (stmt->kind == ast::NodeKind::IncorporateStmt) {
            auto* inc = static_cast<ast::IncorporateNode*>(stmt.get());
            for (const auto& item : inc->items) {
                ctx.imports[item.module] = item.module;
                if (!module::ModuleLoader::instance().load_module(item.module)) continue;
                const auto& all_funcs = module::ModuleLoader::instance().get_functions(item.module);
                if (item.mode == ast::IncorporateMode::Whole) {
                    for (const auto& func : all_funcs) {
                        FunctionInfo info;
                        info.params.clear();
                        for (const auto& pt : func.param_types) {
                            info.params.push_back({pt, pt});
                        }
                        info.return_type = func.return_type;
                        ctx.functions[func.qualified_name].push_back(info);
                    }
                } else {
                    for (const auto& sym : item.symbols) {
                        for (const auto& func : all_funcs) {
                            if (func.name == sym) {
                                FunctionInfo info;
                                info.params.clear();
                                for (const auto& pt : func.param_types) {
                                    info.params.push_back({pt, pt});
                                }
                                info.return_type = func.return_type;
                                ctx.functions[func.qualified_name].push_back(info);
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    for (auto& stmt : program->statements) {
        validate_statement(stmt.get(), ctx);
    }
    pop_scope(ctx);
    return ctx.errors;
}

}
