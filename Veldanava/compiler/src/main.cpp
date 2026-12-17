#include "frontend/parser/parser.h"
#include "frontend/lexer/lexer.h"
#include "backend/codegen/codegen.h"
#include "backend/vm/vm.h"
#include "backend/vm/natives.h"
#include "middle/ownership/ownership.h"
#include "middle/typechecker/typechecker.h"
#include <cmath>
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>

static std::string decode_str(vm::VirtualMachine* v, int val) {
    const auto& pool = v->get_string_pool();
    int idx = vm::string_ref_index(val, pool.size());
    if (idx >= 0) return pool[idx];
    return std::to_string(val);
}

using namespace std;

static void debug_print_tokens(const std::string& src) {
    auto tokens = lexer::tokenize(src);
    for (const auto& t : tokens) {
        cout << (int)t.type << "\t" << t.lexeme << "\t" << t.line << ":" << t.col << "\n";
    }
}

int main(int argc, char** argv) {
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
            cerr << "[PARSE ERROR] " << e.what() << "\n";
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
            typechecker::register_native_function("print", "void", 1, true, true);
            typechecker::register_native_function("scribe", "void", 1, true, true);
            typechecker::register_native_function("range", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("len", "i32", 1, false, false, {"array"});
            typechecker::register_native_function("panic", "void", 1, false, false, {"string"});
            typechecker::register_native_function("math::sqrt", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::sin", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::cos", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::tan", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::abs", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::floor", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::ceil", "i32", 1, false, false, {"i32"});
            typechecker::register_native_function("math::pow", "i32", 2, false, false, {"i32", "i32"});
            typechecker::register_native_function("math::min", "i32", 2, false, false, {"i32", "i32"});
            typechecker::register_native_function("math::max", "i32", 2, false, false, {"i32", "i32"});
            typechecker::register_native_function("string::str_len", "i32", 1, false, false, {"string"});
            typechecker::register_native_function("string::str_concat", "string", 2, false, false, {"string", "string"});
            typechecker::register_native_function("string::str_eq", "i32", 2, false, false, {"string", "string"});
            typechecker::register_native_function("string::substr", "string", 2, false, false, {"string", "i32"});
            typechecker::register_native_function("string::index_of", "i32", 2, false, false, {"string", "string"});
            typechecker::register_native_function("string::char_at", "i32", 2, false, false, {"string", "i32"});
            typechecker::register_native_function("string::int_to_str", "string", 1, false, false, {"i32"});
            typechecker::register_native_function("io::read_line", "string", 0, false, false, {});
            typechecker::register_native_function("io::write_file", "i32", 2, false, false, {"string", "string"});
            typechecker::register_native_function("io::read_file", "string", 1, false, false, {"string"});
            typechecker::register_native_function("strcat", "string", 1, true, true);
            typechecker::register_native_function("malloc", "heap", 1, false, false, {"i32"});
            typechecker::register_native_function("free", "void", 1, false, false, {"heap"});
            typechecker::register_native_function("mem_get", "i32", 2, false, false, {"heap", "i32"});
            typechecker::register_native_function("mem_set", "void", 3, false, false, {"heap", "i32", "i32"});
            typechecker::register_native_function("mem_len", "i32", 1, false, false, {"heap"});
            
            auto type_errors = typechecker::type_check(program.get());
            for (const auto& err : type_errors) {
                std::cerr << "[TYPE ERROR] " << err << "\n";
            }
            if (!type_errors.empty()) {
                return 1;
            }
            
            codegen::CodeGenerator gen;
            auto bytecode = gen.generate(program.get());
            vm::VirtualMachine vm;
            vm.set_strings(gen.get_string_pool());
            for (size_t i = 0; i < gen.get_dragonoid_names().size(); i++) {
                vm.mark_dragonoid(gen.get_dragonoid_regs()[i], gen.get_dragonoid_names()[i]);
            }
            
            vm.register_function("panic", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                std::string msg = argc > 0 ? decode_str(v, argv[0]) : std::string("panic");
                throw std::runtime_error("panic: " + msg);
            }, 1);
            vm.register_function("print", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {

                for (int i = 0; i < argc; i++) {
                    int val = argv[i];
                    if (vm::string_ref_index(val, v->get_string_pool().size()) >= 0) {
                        std::cout << v->get_string_pool()[vm::string_ref_index(val, v->get_string_pool().size())];
                    } else {
                        std::cout << val;
                    }
                    if (i < argc - 1) std::cout << " ";
                }
                std::cout << "\n";
                return 0;
            }, 1);
            
            vm.register_function("range", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? argv[0] : 0;
            }, 1);
            
            vm.register_function("math::sqrt", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? (int)std::sqrt(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::sin", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? (int)std::sin(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::cos", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? (int)std::cos(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::tan", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? (int)std::tan(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::abs", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? std::abs(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::floor", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? (int)std::floor(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::ceil", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                return argc > 0 ? (int)std::ceil(argv[0]) : 0;
            }, 1);
            
            vm.register_function("math::pow", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc >= 2) return (int)std::pow(argv[0], argv[1]);
                return 0;
            }, 2);
            
            // String stdlib
            vm.register_function("string::str_len", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 1) return 0;
                return (int)decode_str(v, argv[0]).size();
            }, 1);

            vm.register_function("string::str_concat", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 2) return 0;
                std::string result = decode_str(v, argv[0]) + decode_str(v, argv[1]);
                return vm::make_string_ref(v->add_string(result));
            }, 2);

            vm.register_function("string::str_eq", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 2) return 0;
                return decode_str(v, argv[0]) == decode_str(v, argv[1]) ? 1 : 0;
            }, 2);

            vm.register_function("string::substr", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 2) return 0;
                std::string s = decode_str(v, argv[0]);
                int start = argv[1];
                if (start < 0) start = 0;
                if (start > (int)s.size()) start = (int)s.size();
                int result = vm::make_string_ref(v->add_string(s.substr(start)));
                return result;
            }, 2);

            vm.register_function("string::index_of", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 2) return -1;
                std::string s = decode_str(v, argv[0]);
                std::string sub = decode_str(v, argv[1]);
                auto pos = s.find(sub);
                return (pos == std::string::npos) ? -1 : (int)pos;
            }, 2);

            vm.register_function("string::char_at", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 2) return 0;
                std::string s = decode_str(v, argv[0]);
                int idx = argv[1];
                if (idx < 0 || idx >= (int)s.size()) return 0;
                return (int)(unsigned char)s[idx];
            }, 2);

            vm.register_function("string::int_to_str", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 1) return 0;
                return vm::make_string_ref(v->add_string(std::to_string(argv[0])));
            }, 1);

            // I/O stdlib
            vm.register_function("io::read_line", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                (void)argc; (void)argv;
                std::string line;
                std::getline(std::cin, line);
                return vm::make_string_ref(v->add_string(line));
            }, 0);

            vm.register_function("io::write_file", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 2) return 0;
                std::string path = decode_str(v, argv[0]);
                std::string content = decode_str(v, argv[1]);
                std::ofstream f(path);
                if (!f.is_open()) return 0;
                f << content;
                return f.good() ? 1 : 0;
            }, 2);

            vm.register_function("io::read_file", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                if (argc < 1) return 0;
                std::string path = decode_str(v, argv[0]);
                std::ifstream f(path);
                if (!f.is_open()) return 0;
                std::stringstream ss;
                ss << f.rdbuf();
                return vm::make_string_ref(v->add_string(ss.str()));
            }, 1);

            vm.register_function("scribe", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                for (int i = 0; i < argc; i++) {
                    int val = argv[i];
                    if (vm::string_ref_index(val, v->get_string_pool().size()) >= 0) {
                        std::cout << v->get_string_pool()[vm::string_ref_index(val, v->get_string_pool().size())];
                    } else {
                        std::cout << val;
                    }
                    if (i < argc - 1) std::cout << " ";
                }
                return 0;
            }, 1);
            
             vm.register_function("strcat", [](vm::VirtualMachine* v, int argc, const int* argv) -> int {
                 std::string result;
                 for (int i = 0; i < argc; i++) {
                     int val = argv[i];
                     if (vm::string_ref_index(val, v->get_string_pool().size()) >= 0) {
                         result += v->get_string_pool()[vm::string_ref_index(val, v->get_string_pool().size())];
                     } else {
                         result += std::to_string(val);
                     }
                 }
                 return vm::make_string_ref(v->add_string(result));
             }, -1);
             
             vm::register_runtime_natives(vm);

             // Hàm extern: đăng ký symbol C (dlsym) trước khi chạy.
             for (const auto& stmt : program->statements) {
                 if (stmt->kind != ast::NodeKind::FuncDef) continue;
                 auto* fn = static_cast<ast::FuncDefNode*>(stmt.get());
                 if (!fn->is_extern) continue;
                 vm.register_extern(fn->name, fn->return_type.empty() ? "i32" : fn->return_type,
                                    static_cast<int>(fn->params.size()));
             }
             
              vm.load(bytecode);
             vm.run(1000000);
             if (vm.live_block_count() > 0) {
                 // Cảnh báo rò rỉ: khối heap còn sống khi chương trình kết thúc.
                 cerr << "[WARNING] " << vm.live_block_count() << " heap block(s) never freed (leak):";
                 for (int id : vm.live_block_ids()) cerr << " " << id;
                 cerr << "\n";
             }
             cout << "[OK] Executed " << argv[1] << "\n";
             return 0;
         } catch (const exception& e) {
             cerr << "[ERROR] " << e.what() << " (file: " << argv[1] << ")\n";
             return 1;
         }
    }

    cout << "Usage: veldanc <file.veldanava>\n";
    return 1;
}