#pragma once
#include "../frontend/ast/ast.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace typechecker {

struct FunctionInfo {
    std::vector<std::pair<std::string, std::string>> params;
    std::string return_type = "origin_integer32";
    int line = 0;
    int col = 0;
    ast::Visibility visibility = ast::Visibility::Public;
    std::string realm;  // realm khai báo; rỗng = gốc chương trình
};

struct NativeFunctionInfo {
    std::string return_type;
    int min_args;
    bool variadic;
    bool accepts_any;
    std::vector<std::string> param_types;
};

struct TypeContext {
    std::vector<std::unordered_map<std::string, std::string>> variable_scopes;
    std::vector<std::unordered_map<std::string, bool>> mutable_scopes;
    std::vector<std::unordered_map<std::string, int>> borrow_scopes;
    std::unordered_map<std::string, std::string> class_fields;
    std::unordered_map<std::string, std::vector<std::pair<std::string, std::string>>> class_field_order;
    std::unordered_map<std::string, std::unordered_map<std::string, FunctionInfo>> class_methods;
    std::unordered_set<std::string> class_names;
    std::unordered_map<std::string, std::vector<FunctionInfo>> functions;
    std::unordered_map<std::string, NativeFunctionInfo> native_functions;
    std::unordered_map<std::string, std::string> imports;
    std::unordered_set<std::string> operators;
    bool ops_all = false;   // Primordial_Actuation: mọi toán tử được cấp phép
    std::string current_function_return_type;
    std::string current_class;   // lớp đang kiểm (thân method); rỗng nếu ngoài lớp
    std::string current_realm;   // realm đang kiểm; rỗng = gốc chương trình
    std::unordered_map<std::string, ast::Visibility> member_vis;  // "Lớp.thànhviên" -> phạm vi
    std::unordered_map<std::string, std::string> class_realm;     // "Lớp" -> realm khai báo
    std::vector<std::string> errors;
};

void register_native_function(const std::string& name, const std::string& return_type, int min_args, bool variadic = false, bool accepts_any = false, const std::vector<std::string>& param_types = {});
// true nếu tên đã được đăng ký là hàm native (dùng để định tuyến mod::fn sang bản native).
bool is_native_registered(const std::string& name);

std::vector<std::string> type_check(ast::ProgramNode* program);

}
