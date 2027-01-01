#include "frontend/parser/parser.h"
#include "frontend/lexer/lexer.h"
#include "backend/native/native_codegen.h"
#include "middle/ownership/ownership.h"
#include "middle/typechecker/typechecker.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#endif

// Chế độ chạy mặc định: biên dịch native ra tệp tạm rồi chạy; trả về mã thoát của chương trình.
// Chỉ Linux x86-64 và Windows x64 (đích của máy đang chạy).
static native::Target host_target() {
#ifdef _WIN32
    return native::Target::WindowsX64;
#else
    return native::Target::LinuxX64;
#endif
}

static std::string shell_quote(const std::string& s) {
#ifdef _WIN32
    return "\"" + s + "\"";
#else
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
#endif
}

static int run_native(ast::ProgramNode* program, const std::vector<std::string>& args, bool& completed) {
    completed = false;
#if !defined(_WIN32) && !defined(__linux__)
    throw std::runtime_error("chế độ chạy trực tiếp chỉ hỗ trợ Linux x86-64 và Windows x64; dùng --native -o <tệp>");
#endif
    namespace fs = std::filesystem;
    std::random_device rd;
    std::string name = "veldanc_run_" + std::to_string(rd()) + std::to_string(rd());
#ifdef _WIN32
    name += ".exe";
#endif
    fs::path exe = fs::temp_directory_path() / name;
    try {
        native::compile_to_elf(program, exe.string(), host_target());
    } catch (const std::exception& e) {
        std::error_code ec;
        fs::remove(exe, ec);
        std::cerr << "[NATIVE ERROR] " << e.what() << "\n";
        return 1;
    }
    std::string cmd = shell_quote(exe.string());
    for (const auto& a : args) cmd += " " + shell_quote(a);
    int status = std::system(cmd.c_str());
    std::error_code ec;
    fs::remove(exe, ec);
#ifdef _WIN32
    return status;
#else
    if (status == -1) return 1;
    if (WIFEXITED(status)) {
        completed = true;
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return 1;
#endif
}

using namespace std;

static void debug_print_tokens(const std::string& src) {
    auto tokens = lexer::tokenize(src);
    for (const auto& t : tokens) {
        cout << (int)t.type << "\t" << t.lexeme << "\t" << t.line << ":" << t.col << "\n";
    }
}

int main(int argc, char** argv) {
    // Cờ: veldanc <file.veldanava> --native -o <file thực thi>
    // Không có --native thì chạy bằng VM như trước.
    std::string native_out;
    bool native_mode = false;
    std::string target_name;  // rỗng = mặc định linux-x64
    std::vector<std::string> program_args;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--native") {
            native_mode = true;
        } else if (a == "-o" && i + 1 < argc) {
            native_out = argv[++i];
        } else if (a == "--target" && i + 1 < argc) {
            target_name = argv[++i];
        } else if (a == "--") {
            for (int j = i + 1; j < argc; ++j) program_args.push_back(argv[j]);
            break;
        } else {
            std::cerr << "Error: unknown option " << a << "\n";
            return 1;
        }
    }
    if (native_mode && native_out.empty()) {
        std::cerr << "Error: --native cần -o <file thực thi>\n";
        return 1;
    }
    native::Target native_target = native::Target::LinuxX64;
    if (!target_name.empty()) {
        if (!native_mode) {
            std::cerr << "Error: --target chỉ dùng cùng --native\n";
            return 1;
        }
        if (!native::parse_target(target_name, native_target)) {
            std::cerr << "Error: hệ đích không hợp lệ '" << target_name
                      << "' (linux-x64, baremetal-x64, windows-x64)\n";
            return 1;
        }
    }
    if (argc > 1) {
        std::string filepath = argv[1];
        size_t dot = filepath.find_last_of('.');
        if (dot == std::string::npos || filepath.substr(dot) != ".veldanava") {
            std::cerr << "Error: veldanc requires .veldanava extension\n";
            return 1;
        }

        ifstream file(argv[1]);
        if (!file.is_open()) {
            cerr << "Error: Cannot open file " << argv[1] << "\n";
            return 1;
        }
        stringstream buffer;
        buffer << file.rdbuf();
        string src = buffer.str();

        std::string first_line = src.substr(0, src.find('\n'));
        bool has_pre_descent = (first_line.find("#Pre_Descent") != std::string::npos);

        if (!has_pre_descent) {
            // Không còn chế độ Hybrid: mọi file .veldanava bắt buộc có #Pre_Descent.
            std::cerr << "[ERROR] #Pre_Descent header is required\n";
            return 1;
        }

        std::unique_ptr<ast::ProgramNode> program;
        try {
            program = parser::parse_source(src);
        } catch (const exception& e) {
            std::string msg = e.what();
            cerr << "[PARSE ERROR] " << msg << "\n";
            return 1;
        }
        try {
            parser::validate_sanctions(program.get());
        } catch (const exception& e) {
            cerr << "[SANCTION ERROR] " << e.what() << "\n";
            return 1;
        }
        try {
            ownership::init();
            ownership::validate_ast(program.get());
        } catch (const exception& e) {
            cerr << "[OWNERSHIP ERROR] " << e.what() << "\n";
            return 1;
        }
        
        try {
            typechecker::register_native_function("revelation", "nihility", 1, true, true);
            typechecker::register_native_function("akashic_record", "nihility", 1, true, true);
            typechecker::register_native_function("domain_span", "origin_integer32", 1, true, false, {"origin_integer32", "origin_integer32"});
            typechecker::register_native_function("cardinality", "origin_integer32", 1, false, false, {"array"});
            typechecker::register_native_function("to_float64", "astral_float64", 1, false, true);
            typechecker::register_native_function("to_float32", "astral_float32", 1, false, true);
            typechecker::register_native_function("to_integer32", "origin_integer32", 1, false, true);
            typechecker::register_native_function("to_integer64", "origin_integer64", 1, false, true);
            typechecker::register_native_function("cataclysm_of_fatality", "nihility", 1, false, false, {"inscription"});
            typechecker::register_native_function("math<->sqrt", "origin_integer32", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("math<->abs", "origin_integer32", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("math<->floor", "origin_integer32", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("math<->ceil", "origin_integer32", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("math<->pow", "origin_integer32", 2, false, false, {"origin_integer32", "origin_integer32"});
            typechecker::register_native_function("math<->min", "origin_integer32", 2, false, false, {"origin_integer32", "origin_integer32"});
            typechecker::register_native_function("math<->max", "origin_integer32", 2, false, false, {"origin_integer32", "origin_integer32"});
            typechecker::register_native_function("chain<->cardinality", "origin_integer32", 1, false, false, {"inscription"});
            typechecker::register_native_function("chain<->rune_fusion", "inscription", 2, false, false, {"inscription", "inscription"});
            typechecker::register_native_function("chain<->concordance", "origin_integer32", 2, false, false, {"inscription", "inscription"});
            typechecker::register_native_function("chain<->fragment", "inscription", 2, false, false, {"inscription", "origin_integer32"});
            typechecker::register_native_function("chain<->seek_rune", "origin_integer32", 2, false, false, {"inscription", "inscription"});
            typechecker::register_native_function("chain<->rune_at", "origin_integer32", 2, false, false, {"inscription", "origin_integer32"});
            typechecker::register_native_function("chain<->rune_from", "inscription", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("origin_integer<->to_inscription", "inscription", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("revelation<->receive_line", "inscription", 0, false, false, {});
            typechecker::register_native_function("revelation<->inscribe_archive", "origin_integer32", 2, false, false, {"inscription", "inscription"});
            typechecker::register_native_function("revelation<->read_archive", "inscription", 1, false, false, {"inscription"});
            typechecker::register_native_function("revelation<->inscribe_bytes", "origin_integer32", 2, false, false, {"inscription", "array[origin_integer32]"});
            typechecker::register_native_function("revelation<->inscribe_heap", "origin_integer32", 2, false, false, {"inscription", "heap"});
            typechecker::register_native_function("revelation<->inscribe_executable", "origin_integer32", 2, false, false, {"inscription", "heap"});
            typechecker::register_native_function("revelation<->reveal_fault", "origin_integer32", 1, false, false, {"inscription"});
            typechecker::register_native_function("invocation_count", "origin_integer32", 0, false, false, {});
            typechecker::register_native_function("invocation_arguments", "inscription", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("rune_fusion", "inscription", 1, true, true);
            typechecker::register_native_function("genesis_memory", "heap", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("manifest", "nihility", 1, false, false, {"heap"});
            // Chỉ có trong chế độ native: cấp phát/giải phóng heap bằng địa chỉ thô.
            typechecker::register_native_function("bare_genesis", "spatial_link_core_to origin_integer32", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("primordial_release", "nihility", 1, false, false, {"spatial_link_core_to origin_integer32"});
            typechecker::register_native_function("akashic_read", "origin_integer32", 2, false, false, {"heap", "origin_integer32"});
            typechecker::register_native_function("akashic_write", "nihility", 3, false, false, {"heap", "origin_integer32", "origin_integer32"});
            typechecker::register_native_function("spatial_measure", "origin_integer32", 1, false, false, {"heap"});
            
            auto type_errors = typechecker::type_check(program.get());
            for (const auto& err : type_errors) {
                std::cerr << "[TYPE ERROR] " << err << "\n";
            }
            if (!type_errors.empty()) {
                return 1;
            }
            
            if (native_mode) {
                try {
                    native::compile_to_elf(program.get(), native_out, native_target);
                } catch (const exception& e) {
                    cerr << "[NATIVE ERROR] " << e.what() << "\n";
                    return 1;
                }
                cout << "[OK] native executable written to " << native_out << "\n";
                return 0;
            }

            bool completed = false;
            int rc = run_native(program.get(), program_args, completed);
            // Giữ hợp đồng CLI của chế độ chạy trực tiếp (như VM cũ): chương trình chạy xong thì in
            // "[OK] Executed"; main -> origin_integer32 thì mã thoát là giá trị trả về nên không coi là lỗi.
            bool main_returns_int = false;
            for (const auto& stmt : program->statements) {
                if (stmt->kind != ast::NodeKind::FuncDef) continue;
                auto* fn = static_cast<ast::FuncDefNode*>(stmt.get());
                if (fn->name == "main" && fn->return_type == "origin_integer32") main_returns_int = true;
            }
            if (completed && (rc == 0 || main_returns_int)) cout << "[OK] Executed " << argv[1] << "\n";
            return rc;
         } catch (const exception& e) {
             cerr << "[ERROR] " << e.what() << " (file: " << argv[1] << ")\n";
             return 1;
         }
    }

    cout << "Usage: veldanc <file.veldanava>\n";
    return 1;
}