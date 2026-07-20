#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include "ast/ast.h"

namespace velzard {

int eval(ast::ProgramNode* program);

struct Value {
    enum class Type { Int, Float, Bool, String, Char, Array, Object, Null } type = Type::Null;
    long long i = 0;
    double f = 0.0;
    bool b = false;
    std::string s;
    std::vector<Value> array;
    std::unordered_map<std::string, Value> object;

    bool is_mutable = true;
    bool preserved = false;
    bool frozen = false;
    bool absolute = false;
    bool fixed = false;
    bool readonly_collection = false;

    Value() = default;
    static Value make_int(long long v) { Value vv; vv.type = Type::Int; vv.i = v; return vv; }
    static Value make_float(double v) { Value vv; vv.type = Type::Float; vv.f = v; return vv; }
    static Value make_bool(bool v) { Value vv; vv.type = Type::Bool; vv.b = v; return vv; }
    static Value make_string(const std::string& v) { Value vv; vv.type = Type::String; vv.s = v; return vv; }
    static Value make_char(char v) { Value vv; vv.type = Type::Char; vv.s = std::string(1, v); return vv; }
    static Value make_null() { Value vv; vv.type = Type::Null; return vv; }

    std::string to_string() const;
    long long as_int() const;
    double as_float() const;
    bool as_bool() const;
};

class Interpreter {
public:
    Interpreter();
    int eval(ast::ProgramNode* program);
    int eval_stmt(ast::Node* node);
    Value eval_expr(ast::Node* node);

private:
    std::vector<std::unordered_map<std::string, Value>> scopes_;

    void push_scope();
    void pop_scope();
    Value* lookup(const std::string& name);
    void declare(const std::string& name, Value v);
    void assign(const std::string& name, Value v, bool is_thaw = false);

    int eval_block(ast::BlockNode* block);
    void exec_stmts(const std::vector<std::unique_ptr<ast::Node>>& stmts);
    Value call_function(const std::string& name, const std::vector<Value>& args);
};

int eval(ast::ProgramNode* program);

}

namespace interpreter {
    using velzard::eval;
}
