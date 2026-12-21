#include "frontend/parser/parser.h"
#include "frontend/lexer/lexer.h"
#include "backend/codegen/codegen.h"
#include "backend/vm/vm.h"
#include "backend/vm/natives.h"
#include "backend/native/native_codegen.h"
#include "middle/ownership/ownership.h"
#include "middle/typechecker/typechecker.h"
#include <cmath>
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>

// Nhận vm::Value (64-bit): tham chiếu chuỗi nằm ở bit cao, cắt xuống int sẽ mất nó.
static std::string decode_str(vm::VirtualMachine* v, vm::Value val) {
    const auto& pool = v->get_string_pool();
    int idx = vm::string_ref_index(val, pool.size());
    if (idx >= 0) return pool[idx];
    return std::to_string(val.n);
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
            typechecker::register_native_function("domain_span", "origin_integer32", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("cardinality", "origin_integer32", 1, false, false, {"array"});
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
            typechecker::register_native_function("origin_integer<->to_inscription", "inscription", 1, false, false, {"origin_integer32"});
            typechecker::register_native_function("revelation<->receive_line", "inscription", 0, false, false, {});
            typechecker::register_native_function("revelation<->inscribe_archive", "origin_integer32", 2, false, false, {"inscription", "inscription"});
            typechecker::register_native_function("revelation<->read_archive", "inscription", 1, false, false, {"inscription"});
            typechecker::register_native_function("revelation<->inscribe_bytes", "origin_integer32", 2, false, false, {"inscription", "array[origin_integer32]"});
            typechecker::register_native_function("revelation<->inscribe_heap", "origin_integer32", 2, false, false, {"inscription", "heap"});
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

            codegen::CodeGenerator gen;
            auto bytecode = gen.generate(program.get());
            vm::VirtualMachine vm;
            vm.set_strings(gen.get_string_pool());
            for (size_t i = 0; i < gen.get_dragonoid_names().size(); i++) {
                vm.mark_dragonoid(gen.get_dragonoid_regs()[i], gen.get_dragonoid_names()[i]);
            }
            
            vm.register_function("cataclysm_of_fatality", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                std::string msg = argc > 0 ? decode_str(v, argv[0]) : std::string("cataclysm_of_fatality");
                throw std::runtime_error("panic: " + msg);
            }, 1);
            // In số không dấu 64 bit (codegen đổi revelation(u64) thành tên này).
            vm.register_function("__revelation_u64", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                (void)v;
                for (int i = 0; i < argc; i++) {
                    std::cout << static_cast<unsigned long long>(argv[i].n);
                    if (i < argc - 1) std::cout << " ";
                }
                std::cout << "\n";
                return 0;
            }, 1);
            vm.register_function("revelation", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {

                for (int i = 0; i < argc; i++) {
                    vm::Value val = argv[i];
                    if (vm::string_ref_index(val, v->get_string_pool().size()) >= 0) {
                        std::cout << v->get_string_pool()[vm::string_ref_index(val, v->get_string_pool().size())];
                    } else {
                        std::cout << val.n;
                    }
                    if (i < argc - 1) std::cout << " ";
                }
                std::cout << "\n";
                return 0;
            }, 1);
            
            for (const char* name : {"bare_genesis", "primordial_release"}) {
                vm.register_function(name, [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                    throw std::runtime_error("raw_alloc/raw_free chỉ chạy được khi biên dịch native (--native)");
                }, 1);
            }

            vm.register_function("domain_span", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                return argc > 0 ? argv[0] : 0;
            }, 1);
            
            vm.register_function("math<->sqrt", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                // Khớp thân module: x <= 0 trả 0 (tránh sqrt âm -> NaN -> int không xác định).
                return (argc > 0 && argv[0].n > 0) ? (int)std::sqrt(argv[0].n) : 0;
            }, 1);
            
            vm.register_function("math<->abs", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                return argc > 0 ? std::abs(argv[0].n) : 0;
            }, 1);
            
            vm.register_function("math<->floor", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                return argc > 0 ? (int)std::floor(argv[0].n) : 0;
            }, 1);
            
            vm.register_function("math<->ceil", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                return argc > 0 ? (int)std::ceil(argv[0].n) : 0;
            }, 1);
            
            vm.register_function("math<->pow", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                // Khớp thân module: mũ âm trả 0.
                if (argc >= 2) return argv[1].n < 0 ? 0 : (int)std::pow(argv[0].n, argv[1].n);
                return 0;
            }, 2);

            vm.register_function("math<->min", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc >= 2) return argv[0].n < argv[1].n ? argv[0].n : argv[1].n;
                return 0;
            }, 2);

            vm.register_function("math<->max", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc >= 2) return argv[0].n > argv[1].n ? argv[0].n : argv[1].n;
                return 0;
            }, 2);
            
            // String stdlib
            vm.register_function("chain<->cardinality", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 1) return 0;
                return (int)decode_str(v, argv[0]).size();
            }, 1);

            vm.register_function("chain<->rune_fusion", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                std::string result = decode_str(v, argv[0]) + decode_str(v, argv[1]);
                return vm::make_string_ref(v->add_string(result));
            }, 2);

            vm.register_function("chain<->concordance", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                return decode_str(v, argv[0]) == decode_str(v, argv[1]) ? 1 : 0;
            }, 2);

            vm.register_function("chain<->fragment", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                std::string s = decode_str(v, argv[0]);
                int start = argv[1].n;
                if (start < 0) start = 0;
                if (start > (int)s.size()) start = (int)s.size();
                vm::Value result = vm::make_string_ref(v->add_string(s.substr(start)));  // 64-bit: không ép int
                return result;
            }, 2);

            vm.register_function("chain<->seek_rune", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return -1;
                std::string s = decode_str(v, argv[0]);
                std::string sub = decode_str(v, argv[1]);
                auto pos = s.find(sub);
                return (pos == std::string::npos) ? -1 : (int)pos;
            }, 2);

            vm.register_function("chain<->rune_at", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                std::string s = decode_str(v, argv[0]);
                int idx = argv[1].n;
                if (idx < 0 || idx >= (int)s.size()) return 0;
                return (int)(unsigned char)s[idx];
            }, 2);

            vm.register_function("origin_integer<->to_inscription", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 1) return 0;
                return vm::make_string_ref(v->add_string(std::to_string(argv[0].n)));
            }, 1);

            // I/O stdlib
            vm.register_function("revelation<->receive_line", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                (void)argc; (void)argv;
                std::string line;
                std::getline(std::cin, line);
                return vm::make_string_ref(v->add_string(line));
            }, 0);

            vm.register_function("revelation<->inscribe_archive", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                std::string path = decode_str(v, argv[0]);
                std::string content = decode_str(v, argv[1]);
                std::ofstream f(path);
                if (!f.is_open()) return 0;
                f << content;
                return f.good() ? 1 : 0;
            }, 2);

            vm.register_function("revelation<->read_archive", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 1) return 0;
                std::string path = decode_str(v, argv[0]);
                std::ifstream f(path);
                if (!f.is_open()) return vm::make_string_ref(v->add_string(""));  // thiếu file: chuỗi rỗng, như native
                std::stringstream ss;
                ss << f.rdbuf();
                return vm::make_string_ref(v->add_string(ss.str()));
            }, 1);

            vm.register_function("akashic_record", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                for (int i = 0; i < argc; i++) {
                    vm::Value val = argv[i];
                    if (vm::string_ref_index(val, v->get_string_pool().size()) >= 0) {
                        std::cout << v->get_string_pool()[vm::string_ref_index(val, v->get_string_pool().size())];
                    } else {
                        std::cout << val.n;
                    }
                    if (i < argc - 1) std::cout << " ";
                }
                return 0;
            }, 1);
            
             vm.register_function("rune_fusion", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                 std::string result;
                 for (int i = 0; i < argc; i++) {
                     vm::Value val = argv[i];
                     if (vm::string_ref_index(val, v->get_string_pool().size()) >= 0) {
                         result += v->get_string_pool()[vm::string_ref_index(val, v->get_string_pool().size())];
                     } else {
                         result += std::to_string(val.n);
                     }
                 }
                 return vm::make_string_ref(v->add_string(result));
             }, -1);
             
             vm.register_function("invocation_count", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                return (int)v->program_args().size();
            }, 0);

            vm.register_function("invocation_arguments", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                // Chỉ số ngoài phạm vi trả chuỗi rỗng (không trả 0 là số).
                if (argc < 1) return vm::make_string_ref(v->add_string(""));
                const auto& a = v->program_args();
                long long i = argv[0].n;
                if (i < 0 || i >= (long long)a.size()) return vm::make_string_ref(v->add_string(""));
                return vm::make_string_ref(v->add_string(a[(size_t)i]));
            }, 1);

            vm.register_function("revelation<->inscribe_bytes", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                std::string path = decode_str(v, argv[0]);
                auto* data = v->array_data((int)argv[1].n);
                if (!data) return 0;
                std::string bytes;
                bytes.reserve(data->size());
                for (vm::Value b : *data) {
                    // Không cắt ngầm: phần tử ngoài 0..255 là lỗi, không ghi gì.
                    if (b.tag != vm::Tag::Int || b.n < 0 || b.n > 255) return 0;
                    bytes.push_back((char)(unsigned char)b.n);
                }
                std::ofstream f(path, std::ios::binary);
                if (!f.is_open()) return 0;
                f.write(bytes.data(), (std::streamsize)bytes.size());
                return f.good() ? 1 : 0;
            }, 2);

            // revelation<->inscribe_heap(path, h): ghi mọi phần tử của khối heap h làm byte.
            // Mỗi phần tử phải nằm trong 0..255; nếu không, trả 0 và không ghi gì (giống inscribe_bytes).
            vm.register_function("revelation<->inscribe_heap", [](vm::VirtualMachine* v, int argc, const vm::Value* argv) -> vm::Value {
                if (argc < 2) return 0;
                std::string path = decode_str(v, argv[0]);
                auto* block = v->live_block((int)argv[1].n);
                if (!block) return 0;
                std::string bytes;
                bytes.reserve(block->size());
                for (vm::Value b : *block) {
                    if (b.tag != vm::Tag::Int || b.n < 0 || b.n > 255) return 0;
                    bytes.push_back((char)(unsigned char)b.n);
                }
                std::ofstream f(path, std::ios::binary);
                if (!f.is_open()) return 0;
                f.write(bytes.data(), (std::streamsize)bytes.size());
                return f.good() ? 1 : 0;
            }, 2);

            vm::register_runtime_natives(vm);

             // Hàm extern: đăng ký symbol C (dlsym) trước khi chạy.
             for (const auto& stmt : program->statements) {
                 if (stmt->kind != ast::NodeKind::FuncDef) continue;
                 auto* fn = static_cast<ast::FuncDefNode*>(stmt.get());
                 if (!fn->is_extern) continue;
                 vm.register_extern(fn->name, fn->return_type.empty() ? "origin_integer32" : fn->return_type,
                                    static_cast<int>(fn->params.size()));
             }
             
              vm.load(bytecode);
             vm.set_program_args(program_args);
             vm.run(1000000);
             // Hết ngân sách lệnh mà chưa kết thúc: báo lỗi, không coi là thành công.
             if (!vm.halted()) throw std::runtime_error("runtime error: vượt quá 1000000 lệnh (có thể lặp vô hạn)");
             if (vm.live_block_count() > 0) {
                 // Cảnh báo rò rỉ: khối heap còn sống khi chương trình kết thúc.
                 cerr << "[WARNING] " << vm.live_block_count() << " heap block(s) never freed (leak):";
                 for (int id : vm.live_block_ids()) cerr << " " << id;
                 cerr << "\n";
             }
             cout << "[OK] Executed " << argv[1] << "\n";
             // main -> origin_integer32: mã thoát là giá trị trả về (8 bit thấp, như POSIX).
             bool main_returns_int = false;
             for (const auto& stmt : program->statements) {
                 if (stmt->kind != ast::NodeKind::FuncDef) continue;
                 auto* fn = static_cast<ast::FuncDefNode*>(stmt.get());
                 if (fn->name == "main" && fn->return_type == "origin_integer32") main_returns_int = true;
             }
             return main_returns_int ? (int)(vm.halt_value().n & 0xFF) : 0;
         } catch (const exception& e) {
             cerr << "[ERROR] " << e.what() << " (file: " << argv[1] << ")\n";
             return 1;
         }
    }

    cout << "Usage: veldanc <file.veldanava>\n";
    return 1;
}