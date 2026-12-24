#include "module_loader.h"
#include "parser/parser.h"
#include "lexer/lexer.h"
#include "ast/ast.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <cctype>
#include <algorithm>

namespace module {

ModuleLoader& ModuleLoader::instance() {
    static ModuleLoader loader;
    return loader;
}

static std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

static bool starts_with(const std::string& value, const std::string& prefix) {
    return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

static void collect_namespace_functions(ast::Node* node, const std::string& ns, std::vector<FunctionSignature>& funcs, std::unordered_map<std::string, std::string>& func_to_module) {
    if (!node) return;
    if (node->kind == ast::NodeKind::NamespaceDecl) {
        auto* ns_decl = static_cast<ast::NamespaceDeclNode*>(node);
        std::string current_ns = ns_decl->name;
        for (auto& child : ns_decl->body) {
            if (child->kind == ast::NodeKind::FuncDef) {
                auto* func = static_cast<ast::FuncDefNode*>(child.get());
                if (!func->is_exported) continue;
                FunctionSignature sig;
                sig.name = func->name;
                sig.qualified_name = current_ns + "<->" + func->name;
                for (auto& param : func->params) {
                    sig.param_types.push_back(param.second);
                }
                sig.return_type = func->return_type.empty() ? "origin_integer32" : func->return_type;
                funcs.push_back(sig);
                func_to_module[sig.qualified_name] = current_ns;
            }
        }
    } else if (node->kind == ast::NodeKind::Block) {
        auto* block = static_cast<ast::BlockNode*>(node);
        for (auto& child : block->statements) {
            collect_namespace_functions(child.get(), ns, funcs, func_to_module);
        }
    }
}

bool ModuleLoader::load_module(const std::string& name) {
    if (loaded_modules_.count(name)) return true;

    std::string path = "modules/" + name + ".veldanava";
    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string src = buffer.str();

    bool has_gates = src.find("#Pre_Descent") != std::string::npos;
    bool has_genesis_block = src.find("Genesis:") != std::string::npos
                          || src.find("genesis:") != std::string::npos;

    // Module dùng cú pháp trần — sinh block Genesis: (nấc 2) thay cho
    // prefix. CHÚ Ý: block phải đứng SAU gate (#Pre_Descent/Primordial_Regalia)
    // vì check_permission cần god mode; với module có sẵn header, chèn sau
    // dòng gate cuối cùng.
    const std::string auto_genesis_block =
        "Genesis:\n    invoke;\n    verdict;\n    nextlaw;\n    otherwise;\n    endure;\n"
        "    traverse;\n    establish;\n    immutable;\n    vessel_of_creation;\n    deliverance;\n"
        "    absolute_severance;\n    cycle_shift;\n    genus;\n    composaggregate;\n    fate;\n;\n\n";

    std::string transformed;
    if (!has_gates) {
        transformed += "Primordial_Regalia;\n\n";
        if (!has_genesis_block) transformed += auto_genesis_block;
        transformed += src;
    } else if (!has_genesis_block) {
        size_t insert_pos = 0;
        size_t eden = src.find("#Beginning_Eden");
        size_t gate = (eden != std::string::npos) ? eden : src.find("#Pre_Descent");
        if (gate != std::string::npos) {
            size_t nl = src.find('\n', gate);
            insert_pos = (nl != std::string::npos) ? nl + 1 : src.size();
        }
        transformed = src.substr(0, insert_pos) + auto_genesis_block + src.substr(insert_pos);
    } else {
        transformed = src;
    }

    try {
        auto ast = parser::parse_source(transformed);
        if (!ast) return false;
        // Module có sẵn được miễn kiểm cấp phép (xem docs/design/licensing.md, mục 6).

        std::vector<FunctionSignature> funcs;
        for (auto& stmt : ast->statements) {
            if (stmt->kind == ast::NodeKind::FuncDef) {
                auto* decl = static_cast<ast::FuncDefNode*>(stmt.get());
                FunctionSignature sig;
                sig.name = decl->name;
                sig.qualified_name = name + "<->" + decl->name;
                for (auto& param : decl->params) {
                    sig.param_types.push_back(param.second);
                }
                sig.return_type = decl->return_type.empty() ? "origin_integer32" : decl->return_type;
                funcs.push_back(sig);
                function_to_module_[sig.qualified_name] = name;
            } else if (stmt->kind == ast::NodeKind::NamespaceDecl) {
                collect_namespace_functions(stmt.get(), name, funcs, function_to_module_);
            }
        }

        module_functions_[name] = funcs;
        module_asts_[name] = std::move(ast);
        loaded_modules_[name] = true;
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Module load error: " << e.what() << "\n";
        return false;
    }
}

const std::vector<FunctionSignature>& ModuleLoader::get_functions(const std::string& module) const {
    static std::vector<FunctionSignature> empty;
    auto it = module_functions_.find(module);
    if (it != module_functions_.end()) {
        return it->second;
    }
    return empty;
}

std::vector<FunctionSignature> ModuleLoader::get_functions_in_namespace(const std::string& ns) const {
    std::vector<FunctionSignature> result;
    for (const auto& [mod, funcs] : module_functions_) {
        for (const auto& func : funcs) {
            if (starts_with(func.qualified_name, ns + "<->")) {
                result.push_back(func);
            }
        }
    }
    return result;
}

const ast::ProgramNode* ModuleLoader::get_module_ast(const std::string& name) const {
    auto it = module_asts_.find(name);
    if (it != module_asts_.end()) {
        return it->second.get();
    }
    return nullptr;
}

std::string ModuleLoader::get_module_for_function(const std::string& qualified_name) const {
    auto it = function_to_module_.find(qualified_name);
    if (it != function_to_module_.end()) {
        return it->second;
    }
    return {};
}

std::vector<std::string> ModuleLoader::get_loaded_modules() const {
    std::vector<std::string> modules;
    for (const auto& [name, loaded] : loaded_modules_) {
        if (loaded) modules.push_back(name);
    }
    return modules;
}

bool ModuleLoader::is_loaded(const std::string& name) const {
    auto it = loaded_modules_.find(name);
    return it != loaded_modules_.end() && it->second;
}

}