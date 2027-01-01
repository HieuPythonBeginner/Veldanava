#include "backend/native/native_codegen.h"

#include "vel/native/x64_pe.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "vel/native/x64_elf.h"
#include "frontend/module/module_loader.h"
#include "frontend/lexer/char_literal.h"

// Mô hình sinh mã (đơn giản, đúng trước, nhanh sau):
//   - Mỗi biểu thức đưa kết quả vào rax. Toán hạng trung gian đẩy lên stack.
//   - Hàm: tham số đẩy lên stack trước khi CALL; biến cục bộ ở [rbp - 8k].
//   - Mọi giá trị chiếm 8 byte. i32 luôn được mở rộng dấu (movsxd) sau phép toán.
//   - Con trỏ "ptr i32" là con trỏ "mập" 2 từ: rax = địa chỉ, rdx = con trỏ tới bộ mô tả
//     {lo, hi} của vùng hợp lệ (mảng cục bộ/toàn cục, khối bare_genesis, hoặc ô trong khung cho &x).
//     Mọi lần đọc/ghi qua con trỏ kiểm tra lo <= addr && addr+4 <= hi và rdx != 0.
//   - Runtime (in số, cấp/giải phóng heap, báo lỗi) được viết bằng chính mã máy này.
// Chưa có: GC, chuỗi động, class, import, FFI, mảng toàn cục/tham số/trả về.

namespace native {
namespace {

// Hàm của module được biên dịch từ thân .veldanava. Các hàm khác trong module (io, string,
// sin/cos/tan) có thân chỉ là stub, VM dùng native C++ thay thế; native chưa có bản tương đương
// nên gọi tới sẽ báo lỗi biên dịch, không trả 0 âm thầm. Các hàm math dưới đây đã đối chiếu
// với native VM (main.cpp) để khớp kết quả.
// Module đi kèm repo (modules/*.veldanava). Module khác là module người dùng viết (VM cũng nạp được).
const std::set<std::string> kShippedModules = {"math", "chain", "origin_integer", "revelation"};

const std::set<std::string> kModuleBodyFuncs = {
    "math<->abs", "math<->min", "math<->max", "math<->floor", "math<->ceil", "math<->sqrt", "math<->pow",
    "math<->sin", "math<->cos", "math<->tan",
};

// ---------------------------------------------------------------- bộ mã hóa ----

// Thao tác hệ điều hành mà backend dùng. Số hiệu nằm ở một chỗ (sys_nr); đổi hệ điều hành thì đổi bảng này.
// Hiện chỉ có số hiệu Linux x86-64. Read dùng xor eax,eax (2 byte) như mã cũ, để ELF không đổi.
enum class Sys : std::int32_t { Read = 0, Write = 1, Open = 2, Close = 3, Lseek = 8, Mmap = 9, Munmap = 11, Madvise = 28, Chmod = 90, Exit = 60 };

class Asm {
public:
    std::vector<std::uint8_t> code;
    Target target_ = Target::LinuxX64;
    int bare_write_ = -1, bare_read_ = -1, bare_halt_ = -1;  // routine thay syscall (baremetal)
    int win_write_ = -1, win_read_ = -1, win_exit_ = -1, win_mmap_ = -1, win_munmap_ = -1, win_madvise_ = -1;  // routine Windows
    int win_open_ = -1, win_close_ = -1, win_lseek_ = -1;
    std::vector<vel::native::PeExtRef> ext_refs_;  // lệnh call [IAT] cần vá khi ghi PE

    int new_label() {
        labels_.push_back(-1);
        return static_cast<int>(labels_.size()) - 1;
    }
    void bind(int label) { labels_[label] = static_cast<long>(code.size()); }

    void bytes(std::initializer_list<std::uint8_t> bs) { code.insert(code.end(), bs.begin(), bs.end()); }
    // Lớp OS: lệnh syscall duy nhất của backend (hiện chỉ Linux x86-64). Số hiệu do chỗ gọi đặt.
    // call qword [rip+IAT[slot]] (Windows). Vị trí disp32 được ghi lại để PE writer vá.
    void call_iat(std::size_t slot) {
        bytes({0xFF, 0x15});
        ext_refs_.push_back({code.size(), slot});
        imm32(0);
    }
    void sys_insn(Sys s) {
        if (target_ == Target::LinuxX64) {
            bytes({0x0F, 0x05});
            return;
        }
        if (target_ == Target::WindowsX64) {
            switch (s) {
                case Sys::Write: call(win_write_); break;
                case Sys::Read: call(win_read_); break;
                case Sys::Exit: call(win_exit_); break;
                case Sys::Mmap: call(win_mmap_); break;
                case Sys::Munmap: call(win_munmap_); break;
                case Sys::Madvise: call(win_madvise_); break;
                case Sys::Open: call(win_open_); break;
                case Sys::Close: call(win_close_); break;
                case Sys::Lseek: call(win_lseek_); break;
                default: bytes({0x0F, 0x0B}); break;  // ud2: không tới được (builtin đã bị từ chối)
            }
            return;
        }
        switch (s) {
            case Sys::Write: call(bare_write_); break;
            case Sys::Read: call(bare_read_); break;
            case Sys::Exit: jmp(bare_halt_); break;
            case Sys::Munmap: break;                 // bump allocator không trả bộ nhớ lại
            default: bytes({0x0F, 0x0B}); break;     // ud2: thao tác file, không tới được (builtin đã bị từ chối)
        }
    }
    // Nạp số hiệu thao tác vào eax (Linux x86-64).
    void sys_nr(Sys s) {
        if (s == Sys::Read) {
            bytes({0x31, 0xC0});                                 // xor eax, eax
        } else {
            bytes({0xB8});                                       // mov eax, imm32
            imm32(static_cast<std::int32_t>(s));
        }
    }

    void imm32(std::int32_t v) {
        auto u = static_cast<std::uint32_t>(v);
        for (int i = 0; i < 4; ++i) code.push_back(static_cast<std::uint8_t>(u >> (8 * i)));
    }
    void imm64(std::int64_t v) {
        auto u = static_cast<std::uint64_t>(v);
        for (int i = 0; i < 8; ++i) code.push_back(static_cast<std::uint8_t>(u >> (8 * i)));
    }

    // Tham chiếu rel32 tới nhãn code (jmp, jcc, call).
    void jmp(int label) {
        bytes({0xE9});
        label_ref(label);
    }
    void jcc(std::uint8_t second_opcode, int label) {  // 0F 8x rel32
        bytes({0x0F, second_opcode});
        label_ref(label);
    }
    void call(int label) {
        bytes({0xE8});
        label_ref(label);
    }

    // Chuỗi/hằng dữ liệu đặt sau đoạn code. Trả về offset trong vùng dữ liệu.
    std::size_t data_string(const std::string& s) {
        auto it = str_off_.find(s);
        if (it != str_off_.end()) return it->second;
        std::size_t off = data_.size();
        data_.insert(data_.end(), s.begin(), s.end());
        str_off_[s] = off;
        return off;
    }
    // lea rax, [rip + dữ liệu]
    void lea_rax_data(std::size_t off) {
        bytes({0x48, 0x8D, 0x05});
        data_refs_.push_back({code.size(), off});
        imm32(0);
    }
    // lea rsi, [rip + dữ liệu]
    void lea_rsi_data(std::size_t off) {
        bytes({0x48, 0x8D, 0x35});
        data_refs_.push_back({code.size(), off});
        imm32(0);
    }
    // write(1, dữ liệu, len)
    void write_stdout(std::size_t off, std::size_t len) {
        if (len == 0) return;
        lea_rsi_data(off);
        bytes({0xBA});  // mov edx, len
        imm32(static_cast<std::int32_t>(len));
        sys_nr(Sys::Write);  // mov eax, 1 (write)
        bytes({0xBF, 0x01, 0x00, 0x00, 0x00});  // mov edi, 1 (stdout)
        sys_insn(Sys::Write);                    // syscall
    }

    void patch32(std::size_t at, std::int32_t v) {
        auto u = static_cast<std::uint32_t>(v);
        for (int i = 0; i < 4; ++i) code[at + i] = static_cast<std::uint8_t>(u >> (8 * i));
    }

    // lea/mov rip-relative tới biến BSS (offset trong vùng biến toàn cục).
    // Lưu ý: lệnh không được có imm sau disp32 (disp tính từ cuối lệnh).
    void rip_bss(std::initializer_list<std::uint8_t> prefix, std::size_t off) {
        bytes(prefix);
        bss_refs_.push_back({code.size(), off});
        imm32(0);
    }

    // Ghép dữ liệu sau code và vá mọi tham chiếu. BSS nằm ngay sau dữ liệu.
    // pad_to > 1: đệm code tới bội của pad_to trước BSS (PE cần BSS bắt đầu tại ranh giới section).
    void finish(std::size_t pad_to = 1) {
        std::size_t data_base = code.size();
        std::size_t end = data_base + data_.size();
        std::size_t bss_base = pad_to > 1 ? (end + pad_to - 1) / pad_to * pad_to : end;
        for (const auto& f : fixups_) {
            long target = labels_[f.label];
            if (target < 0) throw std::runtime_error("native: nhãn chưa được gắn (lỗi nội bộ)");
            patch32(f.at, static_cast<std::int32_t>(target - static_cast<long>(f.at + 4)));
        }
        for (const auto& d : data_refs_) {
            patch32(d.at, static_cast<std::int32_t>(static_cast<long>(data_base + d.off) -
                                                    static_cast<long>(d.at + 4)));
        }
        for (const auto& d : bss_refs_) {
            patch32(d.at, static_cast<std::int32_t>(static_cast<long>(bss_base + d.off) -
                                                    static_cast<long>(d.at + 4)));
        }
        code.insert(code.end(), data_.begin(), data_.end());
        code.resize(bss_base, 0);
    }

private:
    struct Fixup {
        std::size_t at;
        int label;
    };
    struct DataRef {
        std::size_t at;
        std::size_t off;
    };
    void label_ref(int label) {
        fixups_.push_back({code.size(), label});
        imm32(0);
    }

    std::vector<long> labels_;
    std::vector<Fixup> fixups_;
    std::vector<DataRef> data_refs_;
    std::vector<DataRef> bss_refs_;
    std::vector<std::uint8_t> data_;
    std::map<std::string, std::size_t> str_off_;
};

// Biến toàn cục của runtime (nằm trong BSS, khởi tạo 0).
constexpr std::size_t kHeapHead = 0;  // đầu danh sách khối heap còn sống (kiểm tra primordial_release)
constexpr std::size_t kBssSize = 8;
// Bội của code trên Windows (SectionAlignment của PE): BSS nằm ngay sau code, đúng ranh giới section.
constexpr std::size_t kPeCodePad = 0x1000;
// Biến toàn cục nằm trong BSS ngay sau kHeapHead, mỗi biến 8 byte.
constexpr std::size_t kGlobalsBase = 8;
// Baremetal: heap 32 MiB (nửa đầu 16 MiB cho header, nửa sau cho dữ liệu) và stack 64 KiB nằm trong BSS.
// Header và dữ liệu tách vùng để các khối dữ liệu liền kề nhau, nhờ đó gộp được khối trống.
constexpr std::size_t kBareHeapSize = 32u << 20;
constexpr std::size_t kBareHdrSize = 16u << 20;
constexpr std::size_t kBareStackSize = 64u << 10;

// Mã điều kiện cho setcc/jcc (second opcode byte = 0x80 | cc, setcc = 0x90 | cc).
constexpr std::uint8_t CC_E = 0x4, CC_NE = 0x5, CC_L = 0xC, CC_GE = 0xD, CC_LE = 0xE, CC_G = 0xF;
// Điều kiện không dấu (so sánh u32).
constexpr std::uint8_t CC_B = 0x2, CC_AE = 0x3, CC_BE = 0x6, CC_A = 0x7;

// ------------------------------------------------------------ sinh mã ----------

std::string norm_type(const std::string& t) { return t.empty() ? std::string("origin_integer32") : t; }
bool is_int(const std::string& t) { return t == "origin_integer32" || t == "origin_integer64" || t == "judgment" || t == "origin_unsigned32" || t == "origin_unsigned64"; }
// origin_unsigned32: giá trị 0..2^32-1 (zero-extend). Số học/so sánh/chia/dịch theo không dấu.
bool is_u32(const std::string& t) { return t == "origin_unsigned32"; }
// origin_unsigned64: giá trị 0..2^64-1 (64 bit đầy đủ, không zero-extend). Số học/so sánh/chia/dịch theo không dấu.
bool is_u64(const std::string& t) { return t == "origin_unsigned64"; }
bool is_uns(const std::string& t) { return is_u32(t) || is_u64(t); }
// Literal nguyên (không âm) lớn hơn 2^32-1 không vừa origin_unsigned32.
bool is_int_lit(const ast::Node* n) {
    return n && n->kind == ast::NodeKind::Literal && static_cast<const ast::LiteralNode*>(n)->kind == ast::LiteralKind::Int;
}
// rune là mã Unicode 32 bit: số học và so sánh như số nguyên, nhưng không gán lẫn với i32/i64.
bool is_scalar(const std::string& t) { return is_int(t) || t == "rune"; }
// Kiểu kết quả của phép số học: i64 nếu có một vế i64, ngược lại i32.
std::string wide(const std::string& lt, const std::string& rt) {
    if (lt == "origin_integer64" || rt == "origin_integer64") return std::string("origin_integer64");
    if (is_u64(lt) || is_u64(rt)) return std::string("origin_unsigned64");
    if (is_u32(lt) || is_u32(rt)) return std::string("origin_unsigned32");
    return std::string("origin_integer32");
}
bool is_ptr(const std::string& t) { return t.rfind("spatial_link_core_to ", 0) == 0; }
// Option/Result: uncertainty<T> (tag 0 = void, 1 = existent) và causality<T,E> (tag 1 = fulfilled, 2 = breached).
// Giá trị là cặp hai ô: rax = payload (64-bit), rdx = tag. Tham số, biến, lời gọi dùng cùng cách với con trỏ.
bool starts_with(const std::string& t, const char* p) { return t.rfind(p, 0) == 0; }
bool is_opt(const std::string& t) { return starts_with(t, "uncertainty<") || starts_with(t, "causality<"); }
// heap: khối bộ nhớ từ genesis_memory, biểu diễn như con trỏ (địa chỉ, mô tả); phần tử i32 (4 byte).
bool is_heap(const std::string& t) { return t == "heap"; }
// inscription: chuỗi là cặp (rax = địa chỉ, rdx = độ dài byte).
bool is_str(const std::string& t) { return t == "inscription"; }
// Số thực: astral_float32 (bit f32 ở 32 bit thấp của rax) và astral_float64 (bit f64).
bool is_flt(const std::string& t) { return t == "astral_float32" || t == "astral_float64"; }
// Literal số thực, kể cả dạng có dấu trừ (-2.5): dấu được giữ khi nạp thành bit f32.
bool is_float_lit(const ast::Node* n) {
    if (n && n->kind == ast::NodeKind::UnaryExpr && static_cast<const ast::UnaryExprNode*>(n)->op == ast::UnaryOp::Neg)
        n = static_cast<const ast::UnaryExprNode*>(n)->operand.get();
    return n && n->kind == ast::NodeKind::Literal && static_cast<const ast::LiteralNode*>(n)->kind == ast::LiteralKind::Float;
}
bool is_pair(const std::string& t) { return is_ptr(t) || is_opt(t) || is_heap(t) || is_str(t); }
bool is_arr64(const std::string& t) { return t == "array[origin_integer64]"; }
bool is_arr(const std::string& t) { return t == "array[origin_integer32]" || is_arr64(t); }
int arr_esz(const std::string& t) { return is_arr64(t) ? 8 : 4; }
std::string arr_elem(const std::string& t) { return is_arr64(t) ? "origin_integer64" : "origin_integer32"; }
// Tham số cấp ngoài cùng của head<a,b>; "" nếu không có.
std::vector<std::string> type_args_of(const std::string& t) {
    std::vector<std::string> parts;
    auto lt = t.find('<');
    if (lt == std::string::npos || t.back() != '>') return parts;
    std::string body = t.substr(lt + 1, t.size() - lt - 2);
    int depth = 0;
    std::string cur;
    for (char c : body) {
        if (c == '<') depth++;
        if (c == '>') depth--;
        if (c == ',' && depth == 0) { parts.push_back(cur); cur.clear(); }
        else cur += c;
    }
    parts.push_back(cur);
    return parts;
}
// Khớp kiểu Option/Result; '?' trong kiểu nguồn là tham số chưa biết (hàm dựng sinh ra).
bool opt_match(const std::string& to, const std::string& from) {
    if (to == from) return true;
    if (!is_opt(to) || !is_opt(from)) return false;
    if (to.substr(0, to.find('<')) != from.substr(0, from.find('<'))) return false;
    auto a = type_args_of(to), b = type_args_of(from);
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (b[i] != "?" && a[i] != b[i]) return false;
    }
    return true;
}

// Hàm kernel32 dùng cho runtime Windows; thứ tự phải khớp với slot trong emit_win_io().
const std::vector<std::string>& win_kernel32() {
    static const std::vector<std::string> v = {"GetStdHandle", "WriteFile", "ReadFile", "ExitProcess", "VirtualAlloc",
                                               "VirtualFree", "CreateFileA", "CloseHandle", "SetFilePointerEx",
                                               "GetCommandLineA"};
    return v;
}

// Bảng FFI Windows: tên foreign -> (DLL, tên export). Chỉ gồm hàm có tham số/kết quả là số nguyên;
// sqrt bị loại vì bản C nhận double (truyền int64 sẽ sai ABI).
struct WinFfiFn {
    const char* name;
    const char* dll;
    const char* export_name;
};
const WinFfiFn kWinFfi[] = {
    {"abs", "ucrtbase.dll", "abs"},         {"labs", "ucrtbase.dll", "labs"},       {"llabs", "ucrtbase.dll", "llabs"},
    {"putchar", "ucrtbase.dll", "putchar"}, {"rand", "ucrtbase.dll", "rand"},       {"srand", "ucrtbase.dll", "srand"},
    {"fflush", "ucrtbase.dll", "fflush"},   {"getpid", "ucrtbase.dll", "_getpid"},  {"htonl", "ws2_32.dll", "htonl"},
    {"setsockopt", "ws2_32.dll", "setsockopt"},  // 5 đối số: đối số 5 ở [rsp+32] (kiểm bằng tests/native_ffi_windows_mock)
};

const WinFfiFn* find_win_ffi(const std::string& name) {
    for (const auto& f : kWinFfi) {
        if (name == f.name) return &f;
    }
    return nullptr;
}

std::string win_ffi_names() {
    std::string out;
    for (const auto& f : kWinFfi) {
        if (!out.empty()) out += ", ";
        out += f.name;
    }
    return out;
}

class Gen {
public:
    explicit Gen(ast::ProgramNode* program, Target target = Target::LinuxX64) : prog_(program) {
        target_ = target;
        a_.target_ = target;
    }

    // Gọi trước run(): bật chế độ FFI nếu có extern (Windows: chỉ hàm trong bảng kWinFfi, xem register_extern).
    void enable_ffi_if_declared() {
        for (auto& stmt : prog_->statements) {
            ast::Node* s = stmt.get();
            if (s->kind == ast::NodeKind::FuncDef && static_cast<ast::FuncDefNode*>(s)->is_extern) ffi_ = true;
        }
    }

    // Trước mọi điểm thoát (khi ffi_): fflush(NULL) rồi khôi phục rdi (mã thoát).
    void emit_exit_flush() {
        if (!ffi_) return;
        if (target_ == Target::WindowsX64) {
            bytes({0x57});  // push rdi (mã thoát; rdi là thanh ghi được bảo toàn qua lời gọi)
            emit_win_fflush();
            bytes({0x5F});  // pop rdi
            return;
        }
        bytes({0x57});                // push rdi
        bytes({0x48, 0x89, 0xE3});    // mov rbx, rsp (thoát nên không cần giữ rbx)
        bytes({0x48, 0x83, 0xE4, 0xF0});  // and rsp, -16
        bytes({0x31, 0xFF});          // xor edi, edi (NULL: flush mọi stream)
        bytes({0x31, 0xC0});          // xor eax, eax
        a_.call_iat(fflush_slot_);    // call [GOT fflush]
        bytes({0x48, 0x89, 0xDC});    // mov rsp, rbx
        bytes({0x5F});                // pop rdi
    }

    std::vector<std::uint8_t> run() {
        if (target_ == Target::WindowsX64) {
            import_names_ = win_kernel32();  // slot 0..9 cho runtime
            import_dll_.assign(import_names_.size(), "");
        }
        fflush_slot_ = import_names_.size();
        if (ffi_) add_import("fflush", "");
        // Windows + foreign: stdout của CRT ở chế độ binary (_setmode(1, _O_BINARY)) để putchar(10) ra '\n' như revelation.
        if (target_ == Target::WindowsX64 && ffi_) {
            setmode_slot_ = import_names_.size();
            add_import("_setmode", "ucrtbase.dll");
        }
        // 1. Thu thập hàm; kiểm tra cấu trúc top-level.
        std::vector<ast::Node*> funcs;
        for (auto& stmt : prog_->statements) {
            ast::Node* s = stmt.get();
            if (s->kind == ast::NodeKind::FuncDef) {
                auto* f = static_cast<ast::FuncDefNode*>(s);
                // foreign cần liên kết động (dlsym) của VM, đã bỏ: native không hỗ trợ.
                if (f->is_extern) {
                    register_extern(f);  // FFI: gọi hàm C qua GOT của ELF động (libc/libm)
                    continue;
                }
                add_func(f->name, f->params, f->return_type, f->body.get(), s);
                funcs.push_back(s);
            } else if (s->kind == ast::NodeKind::GenesisDecl &&
                       is_class_kind(static_cast<ast::GenesisDeclNode*>(s)->kind)) {
                register_class(static_cast<ast::GenesisDeclNode*>(s), funcs);
            } else if (s->kind == ast::NodeKind::IncorporateStmt) {
                incorporate(static_cast<ast::IncorporateNode*>(s), funcs);
            } else if (s->kind == ast::NodeKind::NamespaceDecl) {
                // realm <tên>: hàm trong realm được gọi bằng tên đầy đủ <tên><->hàm (giống VM).
                auto* ns = static_cast<ast::NamespaceDeclNode*>(s);
                for (auto& child : ns->body) {
                    if (child->kind != ast::NodeKind::FuncDef) {
                        fail(child.get(), "khai báo trong realm (không phải hàm) chưa được hỗ trợ khi biên dịch native");
                    }
                    auto* f = static_cast<ast::FuncDefNode*>(child.get());
                    if (f->is_extern) fail(child.get(), "foreign trong realm chưa được hỗ trợ khi biên dịch native");
                    const std::string qname = ns->name + "<->" + f->name;
                    if (funcs_.count(qname)) fail(child.get(), "hàm '" + qname + "' bị khai báo trùng");
                    qual_names_[f] = qname;
                    add_func(qname, f->params, f->return_type, f->body.get(), child.get());
                    funcs.push_back(child.get());
                }
            } else if (s->kind == ast::NodeKind::GenesisDecl &&
                       static_cast<ast::GenesisDeclNode*>(s)->kind == "invoke") {
                auto* f = static_cast<ast::GenesisDeclNode*>(s);
                add_func(f->name, f->params, f->return_type, f->body.get(), s);
                funcs.push_back(s);
            }
        }
        // Không có main: lệnh cấp cao nhất là thân của main ngầm (giống VM). Có main: lệnh cấp cao nhất bị bỏ qua.
        const bool has_main = funcs_.find("main") != funcs_.end();
        if (!has_main) {
            add_func("main", {}, "nihility", nullptr, prog_);
            toplevel_node_ = prog_;
            funcs.push_back(prog_);
        }

        for (auto& stmt : prog_->statements) {
            ast::Node* s = stmt.get();
            switch (s->kind) {
                case ast::NodeKind::FuncDef:
                case ast::NodeKind::SanctionBlock:
                case ast::NodeKind::GenesisKeywordBlock:
                    break;
                case ast::NodeKind::GenesisDecl: {
                    auto* d = static_cast<ast::GenesisDeclNode*>(s);
                    if (d->kind == "invoke") break;
                    if (is_class_kind(d->kind)) break;  // đã đăng ký ở bước thu thập
                    if (d->kind == "vessel_of_creation") {
                        global_decls_.push_back(s);  // khởi tạo trước main, theo thứ tự khai báo
                        break;
                    }
                    fail(s, "khai báo '" + d->kind + "' chưa được hỗ trợ khi biên dịch native");
                }
                case ast::NodeKind::VarDecl:
                    global_decls_.push_back(s);
                    break;
                case ast::NodeKind::IncorporateStmt:
                    break;  // đã xử lý ở bước thu thập hàm
                case ast::NodeKind::NamespaceDecl:
                    break;  // hàm trong realm đã đăng ký ở bước thu thập
                case ast::NodeKind::ExportDecl:
                case ast::NodeKind::InitializeHeavenStmt:
                    fail(s, "lệnh top-level này chưa được hỗ trợ khi biên dịch native");
                default:
                    if (!has_main) {
                        toplevel_stmts_.push_back(s);  // thân main ngầm
                        break;
                    }
                    // Giống VM: có main thì lệnh top-level không chạy.
                    std::cerr << "[native] warning: lệnh top-level dòng " << s->line
                              << " bị bỏ qua (VM cũng không thực thi)\n";
                    break;
            }
        }

        // Nhãn runtime cấp trước để mọi nơi (kể cả hàm người dùng) có thể nhảy tới.
        L_print_int_ = a_.new_label();
        L_print_int_err_ = a_.new_label();
        L_print_uint_ = a_.new_label();
        L_raw_alloc_ = a_.new_label();
        L_raw_free_ = a_.new_label();
        L_die_ = a_.new_label();
        L_str_concat_ = a_.new_label();
        L_int_to_str_ = a_.new_label();
        L_char_from_ = a_.new_label();
        L_str_index_ = a_.new_label();
        L_cstr_ = a_.new_label();
        L_pack_ = a_.new_label();
        L_write_all_ = a_.new_label();
        L_read_line_ = a_.new_label();
        if (target_ == Target::LinuxX64) {
            for (long* v : {&linux_heap_ptr_, &linux_heap_end_, &linux_hdr_ptr_, &linux_hdr_base_, &linux_hdr_end_,
                            &linux_free_head_, &linux_hfree_head_}) {
                *v = bss_next_;
                bss_next_ += 8;
            }
        }
        if (target_ == Target::BareMetalX64) {
            bare_free_head_ = bss_next_;
            bss_next_ += 8;
            bare_heap_ptr_ = bss_next_;
            bss_next_ += 8;
            bare_hdr_ptr_ = bss_next_;
            bss_next_ += 8;
            bare_hfree_head_ = bss_next_;
            bss_next_ += 8;
            bss_next_ = (bss_next_ + 15) & ~15L;
            bare_heap_base_ = bss_next_;
            bss_next_ += static_cast<long>(kBareHeapSize);
            bare_heap_end_ = bss_next_;
            bss_next_ += static_cast<long>(kBareStackSize);
            bss_next_ = (bss_next_ + 15) & ~15L;
            bare_stack_top_ = bss_next_;
            static_base_ = bss_next_;  // heap và stack baremetal không tính vào giới hạn biến toàn cục
            a_.bare_write_ = a_.new_label();
            a_.bare_read_ = a_.new_label();
            a_.bare_halt_ = a_.new_label();
        }
        if (target_ == Target::WindowsX64) {
            L_win_argv_ = a_.new_label();
            argv_flag_ = bss_next_;
            bss_next_ += 8;
            win_hdr_base_ = bss_next_;
            bss_next_ += 8;
            win_hdr_ptr_ = bss_next_;
            bss_next_ += 8;
            win_hdr_end_ = bss_next_;
            bss_next_ += 8;
            win_data_ptr_ = bss_next_;
            bss_next_ += 8;
            win_data_end_ = bss_next_;
            bss_next_ += 8;
            win_free_head_ = bss_next_;
            bss_next_ += 8;
            win_hfree_head_ = bss_next_;
            bss_next_ += 8;
            a_.win_write_ = a_.new_label();
            a_.win_read_ = a_.new_label();
            a_.win_exit_ = a_.new_label();
            a_.win_mmap_ = a_.new_label();
            a_.win_munmap_ = a_.new_label();
            a_.win_madvise_ = a_.new_label();
            a_.win_open_ = a_.new_label();
            a_.win_close_ = a_.new_label();
            a_.win_lseek_ = a_.new_label();
        }
        entry_off_ = bss_next_;  // ô lưu rsp lúc vào, cấp trước các biến toàn cục
        bss_next_ += 8;
        bss_size_ = bss_next_;

        // 2. Điểm vào _start: lưu rsp (argc/argv), khởi tạo biến toàn cục, gọi main rồi thoát.
        if (target_ == Target::BareMetalX64) {
            a_.rip_bss({0x48, 0x8D, 0x25}, static_cast<std::size_t>(bare_stack_top_));  // lea rsp, [stack_top]
        }
        a_.rip_bss({0x48, 0x89, 0x25}, static_cast<std::size_t>(entry_off_));  // mov [rip+entry], rsp
        if (target_ == Target::WindowsX64 && ffi_) {
            // _setmode(1, _O_BINARY) theo Win64: shadow 32 byte, rsp căn 16 tại call; giữ rsp qua [rsp+40].
            bytes({0x49, 0x89, 0xE3});              // mov r11, rsp
            bytes({0x48, 0x83, 0xE4, 0xF0});        // and rsp, -16
            bytes({0x48, 0x83, 0xEC, 0x30});        // sub rsp, 48
            bytes({0x4C, 0x89, 0x5C, 0x24, 0x28});  // mov [rsp+40], r11
            bytes({0xB9, 0x01, 0x00, 0x00, 0x00});  // mov ecx, 1 (stdout)
            bytes({0xBA, 0x00, 0x80, 0x00, 0x00});  // mov edx, 0x8000 (_O_BINARY)
            a_.call_iat(setmode_slot_);
            bytes({0x48, 0x8B, 0x64, 0x24, 0x28});  // mov rsp, [rsp+40]
        }
        scopes_.assign(1, {});
        for (ast::Node* g : global_decls_) emit_global_init(g);
        scopes_.clear();
        a_.call(funcs_["main"].label);
        // Mã thoát: main -> origin_integer32 thì rdi = rax (giá trị trả về); còn lại 0.
        // Phải đặt rdi trước khi nạp eax = 60 (mov eax không đụng rdi).
        if (funcs_["main"].ret == "origin_integer32") {
            bytes({0x48, 0x89, 0xC7});  // mov rdi, rax
        } else {
            bytes({0x31, 0xFF});        // xor edi, edi
        }
        emit_exit_flush();
        sys_nr(Sys::Exit);  // mov eax, 60 (exit)
        sys_insn(Sys::Exit);        // syscall

        // 3. Các hàm người dùng.
        for (ast::Node* s : funcs) gen_function(s);

        // 4. Runtime.
        emit_print_int();
        emit_print_uint();
        emit_raw_alloc();
        emit_raw_free();
        emit_die();
        emit_str_concat();
        emit_int_to_str();
        emit_char_from();
        emit_str_index();
        emit_cstr();
        emit_pack();
        emit_write_all();
        emit_read_line();
        if (target_ == Target::BareMetalX64) emit_bare_io();
        if (target_ == Target::WindowsX64) {
            emit_win_io();
            emit_win_argv();
        }

        // PE: code đệm tới 0x1000 để BSS (section riêng, RW) bắt đầu đúng ranh giới section.
        a_.finish(target_ == Target::WindowsX64 ? kPeCodePad : 1);
        return a_.code;
    }

    long bss_size() const { return bss_size_; }
    const std::vector<vel::native::PeExtRef>& ext_refs() const { return a_.ext_refs_; }
    // Tên symbol C cần import (ELF động); chỉ các hàm extern thực sự được gọi.
    const std::vector<std::string>& import_names() const { return import_names_; }
    const std::vector<std::string>& import_dlls() const { return import_dll_; }

private:
    struct Local {
        long disp;                 // cục bộ: offset từ rbp; toàn cục: offset trong BSS
        std::string type;
        bool global = false;
        long len = -1;             // chỉ cho mảng array[i32]: số phần tử cố định
        bool bond = false;         // biến tham chiếu 'bond T': lưu như con trỏ, đọc/ghi tự giải tham chiếu
        // Với biến con trỏ: độ sâu phạm vi sâu nhất của bộ nhớ nó có thể trỏ tới (-1: không trỏ vào khung).
        int stack_depth = -1;
        // Độ sâu phạm vi nơi biến được khai báo (1 = phạm vi ngoài cùng của hàm).
        int depth = 0;
        // Tham số mảng: disp = ô chứa con trỏ tới phần tử, len_disp = ô chứa độ dài (lúc chạy).
        bool dyn = false;
        long len_disp = 0;
        // Ô đôi {lo, hi} mô tả vùng hợp lệ của mảng (cho con trỏ tới phần tử), -1 nếu chưa có.
        // Cục bộ/tham số: disp trong khung; toàn cục: offset trong BSS.
        long desc = -1;
        bool cls = false;   // biến kiểu lớp: khối trường trong khung (hoặc con trỏ tới khối nếu sptr)
        bool sptr = false;  // ô chứa con trỏ tới khối trường (tham số / self)
    };
    struct ClassInfo {
        std::vector<std::pair<std::string, std::string>> fields;  // theo thứ tự khai báo
        std::map<std::string, int> index;
        std::vector<int> off;  // byte offset của từng trường trong khối lớp
        int size = 0;          // tổng byte: trường i32 8 byte (4 dùng), con trỏ 16 byte (địa chỉ + mô tả)
    };
    ast::Node* toplevel_node_ = nullptr;             // nút đại diện cho main ngầm (nếu không có main)
    std::vector<ast::Node*> toplevel_stmts_;         // lệnh cấp cao nhất, là thân main ngầm
    struct Func {
        int label;
        std::vector<std::pair<std::string, std::string>> params;
        std::string ret;
        ast::Node* body = nullptr;  // thân hàm (để phân tích độ dài mảng trả về)
    };

    ast::ProgramNode* prog_;
    Asm a_;
    std::map<std::string, Func> funcs_;
    std::vector<std::map<std::string, Local>> scopes_;
    int slots_ = 0;
    int max_slots_ = 0;
    std::vector<std::pair<int, int>> loops_;  // (nhãn break, nhãn continue); switch dùng continue = -1
    std::map<std::string, Local> globals_;
    std::vector<ast::Node*> global_decls_;
    long bss_size_ = static_cast<long>(kBssSize);
    Target target_ = Target::LinuxX64;
    int L_win_argv_ = -1;   // Windows: tách GetCommandLineA thành khối kiểu argv (lần gọi đầu)
    long argv_flag_ = 0;    // Windows: ô BSS đánh dấu đã tách đối số
    long bare_heap_ptr_ = 0, bare_heap_base_ = 0, bare_heap_end_ = 0, bare_stack_top_ = 0, bare_free_head_ = 0;
    long bare_hdr_ptr_ = 0;  // baremetal: con trỏ bump vùng header (nửa đầu heap)
    long bare_hfree_head_ = 0;  // baremetal: danh sách header đã giải phóng (dùng lại, gen tăng)
    // Heap Linux (BSS): vùng dữ liệu (bump + danh sách trống theo địa chỉ, có cắt và gộp) và vùng header (bump hoặc danh sách header trống, gen 16 bit).
    long linux_heap_ptr_ = 0, linux_heap_end_ = 0, linux_hdr_ptr_ = 0, linux_hdr_base_ = 0, linux_hdr_end_ = 0,
         linux_free_head_ = 0, linux_hfree_head_ = 0;
    // Windows: vùng header (bump hoặc danh sách header trống) cấp một lần 64 MiB.
    long win_hdr_ptr_ = 0, win_hdr_base_ = 0, win_hdr_end_ = 0;
    // Windows: vùng dữ liệu (cấp 256 MiB một lần) và danh sách trống của pool.
    long win_data_ptr_ = 0, win_data_end_ = 0, win_free_head_ = 0;
    long win_hfree_head_ = 0;  // Windows: danh sách header đã giải phóng (dùng lại, gen tăng)
    int L_print_int_err_ = -1;                                             // in số ra stderr
    long bss_next_ = static_cast<long>(kGlobalsBase);  // đầu vùng trống tiếp theo trong BSS
    long static_base_ = 0;  // đầu phần BSS được tính vào kMaxStaticBytes (sau vùng heap/stack baremetal)
    int hidden_id_ = 0;
    std::string cur_ret_;
    // FFI (extern/foreign): hàm C gọi qua GOT. slot = chỉ số GOT, cấp khi gọi lần đầu.
    struct ExternFn {
        std::string name;
        std::vector<std::pair<std::string, std::string>> params;
        std::string ret;
        std::string lib;  // foreign "tên": thư viện khai báo (rỗng = mặc định theo đích)
        std::size_t slot = 0;
        bool used = false;
    };
    std::map<std::string, ExternFn> externs_;
    std::vector<std::string> import_names_;
    std::vector<std::string> import_dll_;  // song song với import_names_: DLL khai báo (rỗng = mặc định)
    void add_import(const std::string& name, const std::string& dll) {
        import_names_.push_back(name);
        import_dll_.push_back(dll);
    }
    // ffi_: chương trình có khai báo foreign (Linux và Windows). Linux: slot 0 của GOT là fflush và mọi
    // điểm thoát gọi fflush(NULL) để không mất đầu ra đệm của stdio (printf/putchar của libc).
    bool ffi_ = false;
    std::size_t setmode_slot_ = 0;  // Windows + foreign: slot IAT của _setmode (ucrtbase), gọi ở _start
    std::size_t fflush_slot_ = 0;  // slot GOT/IAT của fflush (Linux: 0; Windows: sau 10 slot kernel32)
    // Mảng cục bộ trả về theo giá trị: bên gọi cấp đích trong khung của nó, rồi đặt địa chỉ vào ô BSS ret_dst.
    struct PendingDst { bool set = false; bool slot = false; long disp = 0; };  // slot: đích lưu trong ô khung
    PendingDst pending_dst_;                 // đích cho lời gọi hàm kế tiếp (chỉ lời gọi hàm người dùng)
    // Giới hạn bộ nhớ tĩnh của native (kiểm tra lúc biên dịch):
    static constexpr long kMaxArrayElems = 4096;      // số phần tử tối đa của một literal mảng
    static constexpr long kMaxFrameBytes = 65536;     // kích thước khung tối đa của một hàm
    static constexpr long kMaxStaticBytes = 1L << 20; // tổng BSS (biến toàn cục, mảng toàn cục)
    long ret_dst_off_ = -1;                  // ô BSS, cấp khi cần
    long ret_save_disp_ = 0;                 // ô khung lưu đích của hàm đang sinh
    long cur_ret_len_ = 0;                   // độ dài sao chép của hàm đang sinh (0: con trỏ toàn cục)
    std::map<std::string, long> ret_len_cache_;
    std::set<std::string> ret_len_busy_;
    int cur_line_ = 0;

    int L_print_int_ = -1, L_print_uint_ = -1, L_raw_alloc_ = -1, L_raw_free_ = -1, L_die_ = -1, L_str_concat_ = -1, L_int_to_str_ = -1, L_char_from_ = -1, L_str_index_ = -1, L_cstr_ = -1, L_pack_ = -1, L_write_all_ = -1, L_read_line_ = -1;
    long entry_off_ = 0;  // BSS: rsp lúc vào _start (argc ở [rsp], argv ở [rsp+8...])
    std::map<std::string, ClassInfo> classes_;
    bool allow64_ = false;  // cho phép index_addr trên mảng i64 (chỉ đọc/ghi đơn giản đặt cờ này)
    std::map<const ast::Node*, std::string> qual_names_;  // hàm module -> tên module::fn

    // ---------------------------------------------------------- tiện ích ----

    [[noreturn]] void fail(const ast::Node* n, const std::string& msg) {
        int line = n && n->line > 0 ? n->line : cur_line_;
        if (line > 0) throw std::runtime_error("dòng " + std::to_string(line) + ": " + msg);
        throw std::runtime_error(msg);
    }

    void bytes(std::initializer_list<std::uint8_t> bs) { a_.bytes(bs); }

    // Lớp OS: mọi lệnh gọi hệ điều hành của backend đi qua đây (Asm::sys_insn). Số hiệu gọi do chỗ gọi đặt.
    void sys_insn(Sys s) { a_.sys_insn(s); }
    void sys_nr(Sys s) { a_.sys_nr(s); }

    // Literal nguyên gán cho origin_integer64: phải nằm trong dải [.., 2^63-1] (VM: "vượt quá dải").
    void check_i64_lit(ast::Node* e) {
        // -<literal> cũng được kiểm tra như literal (VM từ chối cả -9223372036854775808).
        if (e->kind == ast::NodeKind::UnaryExpr && static_cast<ast::UnaryExprNode*>(e)->op == ast::UnaryOp::Neg) {
            e = static_cast<ast::UnaryExprNode*>(e)->operand.get();
        }
        if (e->kind != ast::NodeKind::Literal) return;
        auto* lit = static_cast<ast::LiteralNode*>(e);
        if (lit->kind != ast::LiteralKind::Int) return;
        unsigned long long uv = 0;
        try {
            uv = std::stoull(lit->value);
        } catch (...) {
            fail(e, "literal '" + lit->value + "' vượt quá dải origin_integer64");
        }
        if (uv > 9223372036854775807ULL) fail(e, "literal '" + lit->value + "' vượt quá dải origin_integer64");
    }
    void check_array_len(ast::Node* at, long len) {
        if (len > kMaxArrayElems) {
            fail(at, "mảng có " + std::to_string(len) + " phần tử, vượt giới hạn " + std::to_string(kMaxArrayElems) +
                         " phần tử khi biên dịch native");
        }
    }
    void check_static_bytes(ast::Node* at) {
        if (bss_next_ - static_base_ > kMaxStaticBytes) {
            fail(at, "tổng biến toàn cục và mảng toàn cục vượt " + std::to_string(kMaxStaticBytes) +
                         " byte khi biên dịch native");
        }
    }

    long ret_dst_bss() {
        if (ret_dst_off_ < 0) {
            ret_dst_off_ = bss_next_;
            bss_next_ += 8;
            bss_size_ = bss_next_;
        }
        return ret_dst_off_;
    }

    // Thu thập khai báo mảng literal cục bộ (tên -> độ dài; -1 nếu trùng tên khác độ dài) và các lệnh return.
    void collect_array_returns(ast::Node* n, std::map<std::string, long>& locals,
                               std::vector<ast::ReturnStmtNode*>& rets) {
        if (!n) return;
        switch (n->kind) {
            case ast::NodeKind::Block:
                for (auto& st : static_cast<ast::BlockNode*>(n)->statements) collect_array_returns(st.get(), locals, rets);
                break;
            case ast::NodeKind::VarDecl: {
                auto* d = static_cast<ast::VarDeclNode*>(n);
                if (norm_type(d->type) == "array[origin_integer32]" && d->initializer &&
                    d->initializer->kind == ast::NodeKind::ArrayLit) {
                    long len = static_cast<long>(static_cast<ast::ArrayLitNode*>(d->initializer.get())->elements.size());
                    auto it = locals.find(d->name);
                    if (it != locals.end() && it->second != len) it->second = -1;
                    else locals[d->name] = len;
                }
                break;
            }
            case ast::NodeKind::IfStmt: {
                auto* i = static_cast<ast::IfStmtNode*>(n);
                collect_array_returns(i->then_block.get(), locals, rets);
                for (auto& ec : i->elif_chain) collect_array_returns(ec.second.get(), locals, rets);
                collect_array_returns(i->else_block.get(), locals, rets);
                break;
            }
            case ast::NodeKind::WhileStmt:
                collect_array_returns(static_cast<ast::WhileStmtNode*>(n)->body.get(), locals, rets);
                break;
            case ast::NodeKind::ForStmt:
                collect_array_returns(static_cast<ast::ForStmtNode*>(n)->body.get(), locals, rets);
                break;
            case ast::NodeKind::SwitchStmt:
                for (auto& c : static_cast<ast::SwitchStmtNode*>(n)->cases) collect_array_returns(c.body.get(), locals, rets);
                break;
            case ast::NodeKind::ReturnStmt:
                rets.push_back(static_cast<ast::ReturnStmtNode*>(n));
                break;
            default:
                break;
        }
    }

    // Độ dài sao chép của hàm trả về mảng: L > 0 nếu mọi lần return là mảng cục bộ literal cùng độ dài
    // (hoặc lời gọi chuyển tiếp), 0 nếu trả về con trỏ tới mảng toàn cục (như trước).
    long array_ret_len(const std::string& fname, ast::Node* at) {
        auto cached = ret_len_cache_.find(fname);
        if (cached != ret_len_cache_.end()) return cached->second;
        auto it = funcs_.find(fname);
        if (it == funcs_.end() || !it->second.body || norm_type(it->second.ret) != "array[origin_integer32]") return 0;
        if (ret_len_busy_.count(fname)) fail(at, "hàm '" + fname + "' trả về mảng đệ quy chưa hỗ trợ khi biên dịch native");
        ret_len_busy_.insert(fname);
        std::map<std::string, long> locals;
        std::vector<ast::ReturnStmtNode*> rets;
        collect_array_returns(it->second.body, locals, rets);
        std::set<std::string> params;
        for (auto& pr : it->second.params) params.insert(pr.first);
        long found = -1;
        for (auto* r : rets) {
            if (!r->value) continue;
            long k = 0;
            ast::Node* v = r->value.get();
            if (v->kind == ast::NodeKind::Identifier) {
                const std::string& nm = static_cast<ast::IdentifierNode*>(v)->name;
                auto lt = locals.find(nm);
                if (lt != locals.end() && !params.count(nm)) {
                    if (lt->second < 0) fail(v, "mảng '" + nm + "' khai báo nhiều lần với độ dài khác nhau");
                    k = lt->second;
                }
            } else if (v->kind == ast::NodeKind::FuncCall) {
                auto* c = static_cast<ast::FuncCallNode*>(v);
                if (!c->receiver) {
                    std::string cn = c->qualified_name.empty() ? c->name : c->qualified_name;
                    if (funcs_.count(cn) && norm_type(funcs_[cn].ret) == "array[origin_integer32]") k = array_ret_len(cn, v);
                }
            }
            if (found == -1) found = k;
            else if (found != k) {
                fail(r, "các lần trả về mảng của hàm '" + fname + "' phải cùng là mảng cục bộ cùng độ dài, hoặc cùng là mảng toàn cục");
            }
        }
        ret_len_busy_.erase(fname);
        long res = found < 0 ? 0 : found;
        ret_len_cache_[fname] = res;
        return res;
    }

    static bool is_ffi_type(const std::string& t) {
        return t == "origin_integer32" || t == "origin_integer64" || t == "origin_unsigned32" ||
               t == "origin_unsigned64" || t == "judgment";
    }

    void register_extern(ast::FuncDefNode* f) {
        if (target_ == Target::WindowsX64 && f->extern_lib.empty() && find_win_ffi(f->name) == nullptr) {
            fail(f, "foreign '" + f->name + "' chưa có trong bảng FFI của Windows (hỗ trợ: " + win_ffi_names() +
                        "; hoặc khai báo DLL: foreign \"tên.dll\")");
        }
        ExternFn ex;
        ex.name = f->name;
        ex.lib = f->extern_lib;
        ex.params = f->params;
        for (const auto& pr : f->params) {
            if (!is_ffi_type(norm_type(pr.second))) {
                fail(f, "foreign '" + f->name + "': kiểu '" + pr.second + "' không hỗ trợ cho FFI");
            }
        }
        ex.ret = f->return_type.empty() ? std::string("origin_integer32") : f->return_type;
        if (ex.ret != "nihility" && !is_ffi_type(ex.ret)) {
            fail(f, "foreign '" + f->name + "': kiểu trả về '" + ex.ret + "' không hỗ trợ cho FFI");
        }
        externs_[f->name] = ex;
    }

    // Gọi hàm C có n > 6 đối số (SysV): 6 đối số đầu nạp từ ngăn xếp tạm vào rdi..r9 (không pop);
    // đối số 7 trở đi chép vào vùng stack ngay tại rsp lúc call (tăng dần, đối số 7 ở thấp nhất).
    // Vùng đó có độ dài 8*kp+8 (kp lẻ để rsp căn 16); ô 8*kp lưu rsp gốc, khôi phục sau call rồi bỏ n đối số đã push.
    void emit_call_many_args(int slot, std::size_t n) {
        static const std::uint8_t kReg[6] = {7, 6, 2, 1, 8, 9};  // rdi, rsi, rdx, rcx, r8, r9
        for (std::size_t i = 0; i < 6; ++i) {
            const std::uint8_t reg = kReg[i];
            bytes({static_cast<std::uint8_t>(reg >= 8 ? 0x4C : 0x48), 0x8B,
                   static_cast<std::uint8_t>(0x80 | ((reg & 7) << 3) | 0x04), 0x24});  // mov reg, [rsp+disp32]
            a_.imm32(static_cast<std::int32_t>(8 * (n - 1 - i)));
        }
        bytes({0x49, 0x89, 0xE2});                    // mov r10, rsp (gốc các đối số đã push)
        bytes({0x48, 0x89, 0xE0});                    // mov rax, rsp
        const std::size_t k = n - 6;                  // số đối số nằm trên stack
        const std::size_t kp = (k % 2 == 1) ? k : k + 1;
        bytes({0x48, 0x83, 0xE4, 0xF0});              // and rsp, -16
        bytes({0x48, 0x81, 0xEC});                    // sub rsp, 8*kp+8
        a_.imm32(static_cast<std::int32_t>(8 * kp + 8));
        for (std::size_t j = 0; j < k; ++j) {
            bytes({0x4D, 0x8B, 0x9A});                // mov r11, [r10+disp32]
            a_.imm32(static_cast<std::int32_t>(8 * (n - 7 - j)));
            bytes({0x4C, 0x89, 0x9C, 0x24});          // mov [rsp+disp32], r11
            a_.imm32(static_cast<std::int32_t>(8 * j));
        }
        bytes({0x48, 0x89, 0x84, 0x24});              // mov [rsp+8*kp], rax (rsp gốc)
        a_.imm32(static_cast<std::int32_t>(8 * kp));
        bytes({0x31, 0xC0});                          // xor eax, eax
        a_.call_iat(slot);                            // call [rip + GOT[slot]]
        bytes({0x48, 0x8B, 0xA4, 0x24});              // mov rsp, [rsp+8*kp]
        a_.imm32(static_cast<std::int32_t>(8 * kp));
        bytes({0x48, 0x81, 0xC4});                    // add rsp, 8*n (bỏ đối số đã push)
        a_.imm32(static_cast<std::int32_t>(8 * n));
    }

    // fflush(NULL) theo Win64: shadow space 32 byte, rsp căn 16 tại call. Không giữ giá trị nào qua lời gọi.
    void emit_win_fflush() {
        bytes({0x49, 0x89, 0xE3});              // mov r11, rsp
        bytes({0x48, 0x83, 0xE4, 0xF0});        // and rsp, -16
        bytes({0x48, 0x83, 0xEC, 0x30});        // sub rsp, 48 (shadow 32 + ô lưu rsp + căn 16)
        bytes({0x4C, 0x89, 0x5C, 0x24, 0x28});  // mov [rsp+40], r11
        bytes({0x31, 0xC9});                    // xor ecx, ecx (NULL: flush mọi stream)
        bytes({0x31, 0xC0});                    // xor eax, eax
        a_.call_iat(fflush_slot_);
        bytes({0x48, 0x8B, 0x64, 0x24, 0x28});  // mov rsp, [rsp+40]
    }

    // Gọi hàm C theo ABI Win64: đối số 1–4 ở rcx, rdx, r8, r9; đối số 5 trở đi ở [rsp+32], [rsp+40], …
    // (sau shadow space 32 byte); rsp căn 16 tại lệnh call. Đối số đã push: đối số i ở [base + 8*(n-1-i)].
    void emit_win_call(std::size_t slot, std::size_t n) {
        const std::size_t m = n > 4 ? n - 4 : 0;
        const std::size_t frame = (40 + 8 * m + 15) / 16 * 16;  // shadow + đối số phụ + ô lưu rsp gốc, căn 16
        static const std::uint8_t kRegIdx[4] = {1, 2, 8, 9};  // rcx, rdx, r8, r9
        bytes({0x49, 0x89, 0xE3});                  // mov r11, rsp (gốc các đối số đã push)
        bytes({0x48, 0x83, 0xE4, 0xF0});            // and rsp, -16
        bytes({0x48, 0x81, 0xEC});                  // sub rsp, frame
        a_.imm32(static_cast<std::int32_t>(frame));
        bytes({0x4C, 0x89, 0x9C, 0x24});            // mov [rsp+frame-8], r11
        a_.imm32(static_cast<std::int32_t>(frame - 8));
        for (std::size_t i = 0; i < n; ++i) {
            const auto disp = static_cast<std::int32_t>(8 * (n - 1 - i));
            if (i < 4) {
                const std::uint8_t reg = kRegIdx[i];
                bytes({static_cast<std::uint8_t>(reg >= 8 ? 0x4D : 0x49), 0x8B,
                       static_cast<std::uint8_t>(0x80 | ((reg & 7) << 3) | 3)});  // mov reg, [r11+disp32]
                a_.imm32(disp);
            } else {
                bytes({0x4D, 0x8B, 0x93});          // mov r10, [r11+disp32]
                a_.imm32(disp);
                bytes({0x4C, 0x89, 0x94, 0x24});    // mov [rsp+disp32], r10
                a_.imm32(static_cast<std::int32_t>(32 + 8 * (i - 4)));
            }
        }
        a_.call_iat(slot);                          // call [rip + IAT[slot]]
        bytes({0x48, 0x8B, 0xA4, 0x24});            // mov rsp, [rsp+frame-8]
        a_.imm32(static_cast<std::int32_t>(frame - 8));
        bytes({0x48, 0x81, 0xC4});                  // add rsp, 8*n (bỏ đối số đã push)
        a_.imm32(static_cast<std::int32_t>(8 * n));
    }

    // Ép kiểu dựng sẵn. to_float64/to_float32: từ origin_integer32/origin_integer64 (làm tròn theo FPU, chế độ
    // mặc định round-to-nearest). to_integer32/to_integer64: từ astral_float32/astral_float64, cắt về 0;
    // NaN hoặc ngoài dải đích báo lỗi lúc chạy. Số thực trong rax dạng bit (f32: 32 bit thấp).
    static std::uint64_t f64_bits(double d) {
        std::uint64_t b = 0;
        std::memcpy(&b, &d, sizeof b);
        return b;
    }
    std::string conv_builtin(ast::FuncCallNode* c) {
        if (c->args.size() != 1) {
            fail(c, "'" + c->name + "' cần 1 đối số, nhận " + std::to_string(c->args.size()));
        }
        const std::string& fn = c->name;
        std::string t = expr(c->args[0].get());
        if (fn == "to_float64" || fn == "to_float32") {
            if (t != "origin_integer32" && t != "origin_integer64") {
                fail(c, "'" + fn + "' cần số nguyên (origin_integer32 hoặc origin_integer64), nhận '" + t + "'");
            }
            if (t == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
            if (fn == "to_float64") {
                bytes({0xF2, 0x48, 0x0F, 0x2A, 0xC0});  // cvtsi2sd xmm0, rax
                bytes({0x66, 0x48, 0x0F, 0x7E, 0xC0});  // movq rax, xmm0
                return "astral_float64";
            }
            bytes({0xF3, 0x48, 0x0F, 0x2A, 0xC0});  // cvtsi2ss xmm0, rax
            bytes({0x66, 0x0F, 0x7E, 0xC0});        // movd eax, xmm0 (xóa 32 bit cao)
            return "astral_float32";
        }
        if (t != "astral_float32" && t != "astral_float64") {
            fail(c, "'" + fn + "' cần số thực (astral_float32 hoặc astral_float64), nhận '" + t + "'");
        }
        if (t == "astral_float32") {
            bytes({0x66, 0x0F, 0x6E, 0xC0});  // movd xmm0, eax
            bytes({0xF3, 0x0F, 0x5A, 0xC0});  // cvtss2sd xmm0, xmm0 (f32 -> f64, chính xác)
        } else {
            bytes({0x66, 0x48, 0x0F, 0x6E, 0xC0});  // movq xmm0, rax
        }
        const int L_ok = a_.new_label();
        if (fn == "to_integer32") {
            bytes({0xF2, 0x48, 0x0F, 0x2C, 0xC0});  // cvttsd2si rax, xmm0 (NaN/ngoài dải -> 0x8000...)
            bytes({0x48, 0x63, 0xC8});              // movsxd rcx, eax
            bytes({0x48, 0x39, 0xC1});              // cmp rcx, rax
            a_.jcc(0x84, L_ok);                     // je: giá trị khớp i32
            die_with("runtime error: số thực ngoài dải origin_integer32 khi ép kiểu (hoặc NaN)");
            a_.bind(L_ok);
            return "origin_integer32";
        }
        // to_integer64: lo <= x < 2^63 (NaN bị loại ở so sánh đầu vì ucomisd đặt CF=1)
        bytes({0x48, 0xB9}); a_.imm64(static_cast<std::int64_t>(f64_bits(-9223372036854775808.0)));
        bytes({0x66, 0x48, 0x0F, 0x6E, 0xC9});  // movq xmm1, rcx
        bytes({0x66, 0x0F, 0x2E, 0xC1});        // ucomisd xmm0, xmm1
        a_.jcc(0x83, L_ok);                     // jae: x >= -2^63
        die_with("runtime error: số thực ngoài dải origin_integer64 khi ép kiểu (hoặc NaN)");
        a_.bind(L_ok);
        const int L_ok2 = a_.new_label();
        bytes({0x48, 0xB9}); a_.imm64(static_cast<std::int64_t>(f64_bits(9223372036854775808.0)));
        bytes({0x66, 0x48, 0x0F, 0x6E, 0xC9});  // movq xmm1, rcx
        bytes({0x66, 0x0F, 0x2E, 0xC1});        // ucomisd xmm0, xmm1
        a_.jcc(0x82, L_ok2);                    // jb: x < 2^63
        die_with("runtime error: số thực ngoài dải origin_integer64 khi ép kiểu (hoặc NaN)");
        a_.bind(L_ok2);
        bytes({0xF2, 0x48, 0x0F, 0x2C, 0xC0});  // cvttsd2si rax, xmm0
        return "origin_integer64";
    }

    // Gọi hàm C theo SysV ABI: đối số ở rdi,rsi,rdx,rcx,r8,r9; rsp căn 16 tại lệnh call.
    std::string extern_call(ast::FuncCallNode* c, const std::string& callee) {
        ExternFn& ex = externs_[callee];
        if (c->args.size() != ex.params.size()) {
            fail(c, "hàm '" + callee + "' cần " + std::to_string(ex.params.size()) + " đối số, nhận " +
                        std::to_string(c->args.size()));
        }
        if (!ex.used) {
            ex.used = true;
            ex.slot = import_names_.size();
            add_import(callee, ex.lib);
        }
        const std::size_t n = c->args.size();
        for (std::size_t i = 0; i < n; ++i) {
            std::string pt = norm_type(ex.params[i].second);
            std::string t = expr(c->args[i].get());
            if (!assignable(pt, t)) {
                fail(c, "đối số " + std::to_string(i + 1) + " của '" + callee + "' cần '" + pt + "', nhận '" + t + "'");
            }
            push_val(t);
        }
        if (target_ == Target::WindowsX64) {
            emit_win_call(ex.slot, n);
        } else if (n <= 6) {
            static const std::vector<std::vector<std::uint8_t>> kPop = {
                {0x5F}, {0x5E}, {0x5A}, {0x59}, {0x41, 0x58}, {0x41, 0x59}};  // pop rdi/rsi/rdx/rcx/r8/r9
            for (std::size_t i = n; i-- > 0;) {
                for (std::uint8_t b : kPop[i]) bytes({b});
            }
            bytes({0x48, 0x89, 0xE0});        // mov rax, rsp
            bytes({0x48, 0x83, 0xE4, 0xF0});  // and rsp, -16
            bytes({0x48, 0x83, 0xEC, 0x08});  // sub rsp, 8
            bytes({0x50});                    // push rax (rsp gốc, khôi phục sau call)
            bytes({0x31, 0xC0});              // xor eax, eax
            a_.call_iat(ex.slot);             // call [rip + GOT[slot]]
            bytes({0x48, 0x8B, 0x24, 0x24});  // mov rsp, [rsp]
        } else {
            emit_call_many_args(ex.slot, n);
        }
        // fflush(NULL) sau mỗi lời gọi C
        if (target_ == Target::WindowsX64) {
            bytes({0x50});  // push rax (kết quả)
            emit_win_fflush();
            bytes({0x58});  // pop rax (kết quả)
        } else {
            bytes({0x50});                    // push rax (kết quả)
            bytes({0x48, 0x89, 0xE0});        // mov rax, rsp
            bytes({0x48, 0x83, 0xE4, 0xF0});  // and rsp, -16
            bytes({0x48, 0x83, 0xEC, 0x08});  // sub rsp, 8
            bytes({0x50});                    // push rax (rsp gốc)
            bytes({0x31, 0xFF});              // xor edi, edi
            bytes({0x31, 0xC0});              // xor eax, eax
            a_.call_iat(fflush_slot_);
            bytes({0x48, 0x8B, 0x24, 0x24});  // mov rsp, [rsp]
            bytes({0x58});                    // pop rax (kết quả)
        }
        const std::string& rt = ex.ret;
        if (rt == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
        else if (rt == "origin_unsigned32") bytes({0x89, 0xC0});  // mov eax, eax
        else if (rt == "judgment") bytes({0x0F, 0xB6, 0xC0});     // movzx eax, al
        return rt;
    }

    void add_func(const std::string& name, const std::vector<std::pair<std::string, std::string>>& params,
                  const std::string& ret, ast::Node* body, ast::Node* at) {
        (void)body;
        if (funcs_.count(name)) fail(at, "hàm '" + name + "' bị khai báo trùng");
        Func f;
        f.label = a_.new_label();
        f.params = params;
        f.ret = ret.empty() ? std::string("nihility") : ret;
        f.body = body;
        funcs_[name] = f;
    }

    void check_type(const ast::Node* n, const std::string& t) {
        if (is_cls(t)) return;
        if (t == "origin_integer32" || t == "origin_integer64" || t == "judgment" || t == "rune" || t == "origin_unsigned32" || t == "origin_unsigned64" || t == "spatial_link_core_to origin_integer32") return;
        if (is_flt(t)) return;
        if (is_heap(t) || is_str(t)) return;
        if (is_opt(t)) {  // Option/Result chỉ mang payload nguyên
            bool ok = true;
            for (const auto& a : type_args_of(t)) ok = ok && is_int(a);
            if (ok && (starts_with(t, "uncertainty<") ? type_args_of(t).size() == 1 : type_args_of(t).size() == 2)) return;
        }
        fail(n, "kiểu '" + t + "' chưa được hỗ trợ khi biên dịch native (chỉ origin_integer32, origin_integer64, origin_unsigned32, origin_unsigned64, astral_float32, astral_float64, judgment, spatial_link_core_to origin_integer32)");
    }

    // i32 → i64 là mở rộng không mất dữ liệu (kể cả hằng số). i64 → i32 bị từ chối.
    bool assignable(const std::string& to, const std::string& from) {
        if (to == from) return true;
        if (is_flt(to) || is_flt(from)) return false;  // số thực không tự đổi kiểu (literal: conv_lit)
        if (is_opt(to) || is_opt(from)) return opt_match(to, from);
        // u64 chỉ gán cho u64 (không tràn xuống i32/i64 hay u32 một cách ngầm).
        if (from == "origin_unsigned64") return to == "origin_unsigned64";
        if (to == "origin_integer64") return is_int(from);
        if (to == "origin_unsigned64") return is_int(from);
        // u32 nhận mọi số nguyên (như VM: số thường tương thích; giá trị âm được hiểu theo mod 2^32 khi dùng).
        if (to == "origin_unsigned32") return is_int(from);
        if (from == "origin_integer64") return false;
        return is_int(to) && is_int(from);
    }

    Local* find_local(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto f = it->find(name);
            if (f != it->end()) return &f->second;
        }
        auto g = globals_.find(name);
        return g != globals_.end() ? &g->second : nullptr;
    }

    void load_var(const Local* l) {
        if (l->global) {
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(l->disp));  // mov rax, [rip+g]
            if (is_pair(l->type)) a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(l->disp + 8));
        } else {
            load_local(l->disp);
            if (is_pair(l->type)) load_local_rdx(l->disp + 8);
        }
    }
    void store_var(const Local* l) {
        if (l->global) {
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(l->disp));  // mov [rip+g], rax
            if (is_pair(l->type)) a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(l->disp + 8));
        } else {
            store_local(l->disp);
            if (is_pair(l->type)) store_local_rdx(l->disp + 8);
        }
    }

    // Có thể là con trỏ trỏ vào khung hàm hiện tại? (&x, &a[i], biến đã mang giá trị như vậy,
    // p + n, hàm có đối số như vậy). Bảo thủ: nghi ngờ thì coi là có.

    Local with_depth(Local l) {
        l.depth = static_cast<int>(scopes_.size());
        return l;
    }

    // Độ sâu phạm vi của bộ nhớ mà &operand trỏ tới; -1 nếu là bộ nhớ toàn cục (sống mãi).
    int addr_depth(ast::Node* operand) {
        if (!operand) return -1;
        if (operand->kind == ast::NodeKind::IndexExpr) {
            auto* ix = static_cast<ast::IndexExprNode*>(operand);
            if (ix->object->kind == ast::NodeKind::Identifier) {
                Local* l = find_local(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
                if (l && l->global) return -1;
                return l ? l->depth : static_cast<int>(scopes_.size());
            }
            return static_cast<int>(scopes_.size());  // bảo thủ
        }
        if (operand->kind == ast::NodeKind::Identifier) {
            Local* l = find_local(static_cast<ast::IdentifierNode*>(operand)->name);
            if (!l) return static_cast<int>(scopes_.size());
            return l->global ? -1 : l->depth;
        }
        return static_cast<int>(scopes_.size());  // bảo thủ
    }

    // Độ sâu lớn nhất của bộ nhớ khung hàm mà biểu thức n có thể mang địa chỉ; -1 nếu không.
    int stack_depth(ast::Node* n) {
        if (!n) return -1;
        switch (n->kind) {
            case ast::NodeKind::AddressOfExpr:
                return addr_depth(static_cast<ast::AddressOfExprNode*>(n)->operand.get());
            case ast::NodeKind::UnaryExpr: {
                auto* u = static_cast<ast::UnaryExprNode*>(n);
                return u->op == ast::UnaryOp::AddressOf ? addr_depth(u->operand.get()) : -1;
            }
            case ast::NodeKind::Identifier: {
                Local* l = find_local(static_cast<ast::IdentifierNode*>(n)->name);
                return l ? l->stack_depth : -1;
            }
            case ast::NodeKind::BinaryExpr: {
                auto* b = static_cast<ast::BinaryExprNode*>(n);
                if (b->op != ast::BinaryOp::Add) return -1;
                return std::max(stack_depth(b->left.get()), stack_depth(b->right.get()));
            }
            case ast::NodeKind::FuncCall: {
                auto* c = static_cast<ast::FuncCallNode*>(n);
                int d = -1;
                for (auto& arg : c->args) d = std::max(d, stack_depth(arg.get()));
                return d;
            }
            case ast::NodeKind::MemberExpr: {  // trường con trỏ của biến lớp: độ sâu được ghi trên biến
                auto* m = static_cast<ast::MemberExprNode*>(n);
                if (!m->object || m->object->kind != ast::NodeKind::Identifier) return -1;
                Local* l = find_local(static_cast<ast::IdentifierNode*>(m->object.get())->name);
                if (!l || !l->cls) return -1;
                const ClassInfo& ci = classes_.at(l->type);
                auto it = ci.index.find(m->field);
                if (it == ci.index.end() || ci.fields[static_cast<std::size_t>(it->second)].second == "origin_integer32") return -1;
                return l->stack_depth;
            }
            default:
                return -1;
        }
    }

    void load_local(long disp) {
        bytes({0x48, 0x8B, 0x85});  // mov rax, [rbp+disp32]
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    void store_local(long disp) {
        bytes({0x48, 0x89, 0x85});  // mov [rbp+disp32], rax
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    void load_local_rdx(long disp) {
        bytes({0x48, 0x8B, 0x95});  // mov rdx, [rbp+disp32]
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    void store_local_rdx(long disp) {
        bytes({0x48, 0x89, 0x95});  // mov [rbp+disp32], rdx
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    void lea_local_rdx(long disp) {
        bytes({0x48, 0x8D, 0x95});  // lea rdx, [rbp+disp32]
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    // Đẩy một giá trị: con trỏ đẩy mô tả (rdx) trước, địa chỉ (rax) sau; số khác chỉ đẩy rax.
    void push_val(const std::string& t) {
        if (is_pair(t)) bytes({0x52});  // push rdx
        bytes({0x50});                 // push rax
    }
    // Con trỏ heap = rax (địa chỉ) + rdx = H | (gen << 48), H là địa chỉ header (48 bit thấp), gen 16 bit.
    // Mô tả tĩnh (stack, toàn cục) có gen = 0 và không kiểm gen. Header lưu gen tại +24.
    // emit_hdr_mask: r8 = H (bỏ mã sinh). Không làm hỏng rdx, rax, rcx.
    void emit_hdr_mask() {
        bytes({0x49, 0x89, 0xD0});          // mov r8, rdx
        bytes({0x49, 0xC1, 0xE0, 0x10});    // shl r8, 16
        bytes({0x49, 0xC1, 0xE8, 0x10});    // shr r8, 16 (r8 = header)
    }
    // emit_tag_rdx: rdx = header | (gen << 48), gen lấy từ [rdx+24]. Hủy rcx.
    void emit_tag_rdx() {
        bytes({0x48, 0x8B, 0x4A, 0x18});    // mov rcx, [rdx+24]
        bytes({0x48, 0xC1, 0xE1, 0x30});    // shl rcx, 48
        bytes({0x48, 0x09, 0xCA});          // or rdx, rcx
    }
    // Tăng gen của header (1..65535, vòng lại 1): rcx = gen cũ + 1; [hdr+24] = rcx. Hủy rcx.
    void emit_gen_bump(bool r11) {
        int ok = a_.new_label();
        if (r11) bytes({0x49, 0x8B, 0x4B, 0x18});  // mov rcx, [r11+24]
        else bytes({0x48, 0x8B, 0x4A, 0x18});      // mov rcx, [rdx+24]
        bytes({0x48, 0xFF, 0xC1});          // inc rcx
        bytes({0x48, 0x81, 0xF9, 0xFF, 0xFF, 0x00, 0x00});  // cmp rcx, 0xFFFF
        a_.jcc(0x86, ok);                   // jbe
        bytes({0xB9, 0x01, 0x00, 0x00, 0x00});  // mov ecx, 1
        a_.bind(ok);
        bytes({static_cast<std::uint8_t>(r11 ? 0x49 : 0x48), 0x89, static_cast<std::uint8_t>(r11 ? 0x4B : 0x4A), 0x18});  // mov [hdr+24], rcx
    }
    // emit_gen_match: r8 = header; so gen của rdx (bits 48..63) với [r8+24]; khác thì nhảy tới bad. Hủy r9.
    void emit_gen_match(int bad) {
        bytes({0x49, 0x89, 0xD1});              // mov r9, rdx
        bytes({0x49, 0xC1, 0xE9, 0x30});        // shr r9, 48
        bytes({0x4D, 0x3B, 0x48, 0x18});        // cmp r9, [r8+24]
        a_.jcc(0x85, bad);                      // jne
    }
    // Con trỏ dùng sau khi header đã cấp lại cho khối khác (gen khác): báo use after free.
    void emit_uaf_die(const char* op) {
        die_with(op ? "runtime error: " + std::string(op) + ": use after free of heap block"
                    : std::string("runtime error: con trỏ dùng sau khi giải phóng (use after free)"));
    }
    // Kiểm tra truy cập i32 qua con trỏ (rax = địa chỉ, rdx = mô tả có gen). Không làm hỏng rcx, rdx, rax.
    void check_access(const char* op = nullptr) {
        int gen_ok = a_.new_label();
        int ok1 = a_.new_label();
        int ok2 = a_.new_label();
        int ok3 = a_.new_label();
        bytes({0x48, 0x85, 0xD2});  // test rdx, rdx
        a_.jcc(0x85, ok1);          // jne
        die_with("runtime error: con trỏ null được dùng để đọc/ghi");
        a_.bind(ok1);
        emit_hdr_mask();                    // r8 = header
        bytes({0x49, 0x89, 0xD1});          // mov r9, rdx
        bytes({0x49, 0xC1, 0xE9, 0x30});    // shr r9, 48 (gen; 0 = mô tả tĩnh)
        bytes({0x4D, 0x85, 0xC9});          // test r9, r9
        a_.jcc(0x84, gen_ok);               // jz: không kiểm gen
        bytes({0x4D, 0x3B, 0x48, 0x18});    // cmp r9, [r8+24]      (gen)
        a_.jcc(0x84, gen_ok);               // je: đúng thế hệ
        emit_uaf_die(op);                   // header đã cấp lại cho khối khác
        a_.bind(gen_ok);
        bytes({0x49, 0x3B, 0x00});          // cmp rax, [r8]        (lo)
        a_.jcc(0x83, ok2);                  // jae: addr >= lo
        emit_bounds_fail(op);
        a_.bind(ok2);
        bytes({0x4C, 0x8D, 0x48, 0x04});    // lea r9, [rax+4]
        bytes({0x4D, 0x3B, 0x48, 0x08});    // cmp r9, [r8+8]       (hi)
        a_.jcc(0x86, ok3);                  // jbe: addr+4 <= hi
        emit_bounds_fail(op);
        a_.bind(ok3);
    }

    void lea_local(long disp) {
        bytes({0x48, 0x8D, 0x85});  // lea rax, [rbp+disp32]
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    void mov_rax_imm(std::int64_t v) {
        if (v >= INT32_MIN && v <= INT32_MAX) {
            bytes({0x48, 0xC7, 0xC0});  // mov rax, simm32
            a_.imm32(static_cast<std::int32_t>(v));
        } else {
            bytes({0x48, 0xB8});  // movabs rax, imm64
            a_.imm64(v);
        }
    }
    void test_rax() { bytes({0x48, 0x85, 0xC0}); }
    void movsxd_eax() { bytes({0x48, 0x63, 0xC0}); }  // rax = sign_extend(eax)
    void zext_eax() { bytes({0x89, 0xC0}); }          // mov eax, eax: rax = zero_extend(eax)
    void zext_ecx() { bytes({0x89, 0xC9}); }          // mov ecx, ecx

    // Literal lớn hơn 2^32-1 không thể gán cho origin_unsigned32.
    void check_u32_lit(ast::Node* src, const std::string& to) {
        if (!is_u32(norm_type(to)) || !is_int_lit(src)) return;
        unsigned long long v = 0;
        try { v = std::stoull(static_cast<ast::LiteralNode*>(src)->value); } catch (...) { return; }
        if (v > 4294967295ULL) fail(src, "literal '" + static_cast<ast::LiteralNode*>(src)->value + "' vượt quá dải origin_unsigned32");
    }
    void epilogue() {
        bytes({0x48, 0x89, 0xEC});  // mov rsp, rbp
        bytes({0x5D});              // pop rbp
        bytes({0xC3});              // ret
    }
    void write_text(const std::string& s) {
        if (s.empty()) return;
        a_.write_stdout(a_.data_string(s), s.size());
    }
    // Lỗi runtime: ghi msg ra stderr và thoát mã 1. Không quay lại.
    // Ghi chuỗi ra stderr. Hủy rax, rcx, rdx, rsi, rdi, r11.
    void write_err(const std::string& s) {
        if (s.empty()) return;
        a_.lea_rsi_data(a_.data_string(s));
        bytes({0xBA});  // mov edx, len
        a_.imm32(static_cast<std::int32_t>(s.size()));
        sys_nr(Sys::Write);
        bytes({0xBF, 0x02, 0x00, 0x00, 0x00});  // mov edi, 2 (stderr)
        sys_insn(Sys::Write);
    }

    // Thoát mã 1 với thông báo: prefix + rax + middle + rcx + "\n" (rax, rcx là số có dấu).
    void die_index(const std::string& prefix, const std::string& middle) {
        bytes({0x50, 0x51});                      // push rax (chỉ số); push rcx (độ dài)
        write_err(prefix);
        bytes({0x48, 0x8B, 0x44, 0x24, 0x08});    // mov rax, [rsp+8]
        a_.call(L_print_int_err_);
        write_err(middle);
        bytes({0x48, 0x8B, 0x04, 0x24});          // mov rax, [rsp]
        a_.call(L_print_int_err_);
        write_err("\n");
        sys_nr(Sys::Exit);
        bytes({0xBF, 0x01, 0x00, 0x00, 0x00});    // mov edi, 1
        sys_insn(Sys::Exit);
    }

    // Truy cập ngoài vùng (rdx = mô tả {lo, hi}, rcx = chỉ số nếu có op). Mô tả đã giải phóng có lo = 1, hi = 0.
    void emit_bounds_fail(const char* op) {
        int not_freed = a_.new_label();
        emit_hdr_mask();                          // r8 = header
        bytes({0x49, 0x83, 0x38, 0x01});          // cmp qword [r8], 1
        a_.jcc(0x85, not_freed);                  // jne
        die_with(op ? "runtime error: " + std::string(op) + ": use after free of heap block"
                    : std::string("runtime error: con trỏ dùng sau khi giải phóng (use after free)"));
        a_.bind(not_freed);
        if (!op) {
            die_with("runtime error: con trỏ truy cập ngoài vùng hợp lệ (out of bounds)");
            return;
        }
        bytes({0x48, 0x89, 0xC8});                // mov rax, rcx (chỉ số)
        bytes({0x49, 0x8B, 0x48, 0x08});          // mov rcx, [r8+8] (hi)
        bytes({0x49, 0x2B, 0x08});                // sub rcx, [r8]   (lo)
        bytes({0x48, 0xC1, 0xE9, 0x02});          // shr rcx, 2 (độ dài tính theo phần tử i32)
        die_index("runtime error: " + std::string(op) + " index ", " out of bounds for heap block of length ");
    }

    void die_with(const std::string& msg) {
        std::string full = msg + "\n";
        a_.lea_rsi_data(a_.data_string(full));
        bytes({0xBA});
        a_.imm32(static_cast<std::int32_t>(full.size()));
        a_.jmp(L_die_);
    }

    // ------------------------------------------------------------- hàm ----

    // Đưa các hàm từ Incorporate vào bảng hàm (tên đầy đủ module::fn).
    void incorporate(ast::IncorporateNode* inc, std::vector<ast::Node*>& funcs) {
        for (const auto& item : inc->items) {
            auto& loader = module::ModuleLoader::instance();
            if (!loader.load_module(item.module)) fail(inc, "không tải được module '" + item.module + "'");
            const ast::ProgramNode* mod = loader.get_module_ast(item.module);
            if (!mod) continue;
            for (const auto& stmt : mod->statements) {
                if (stmt->kind != ast::NodeKind::NamespaceDecl) continue;
                auto* ns = static_cast<ast::NamespaceDeclNode*>(stmt.get());
                for (const auto& child : ns->body) {
                    if (child->kind != ast::NodeKind::FuncDef) continue;
                    auto* f = static_cast<ast::FuncDefNode*>(child.get());
                    if (!f->is_exported || f->is_extern) continue;
                    if (item.mode == ast::IncorporateMode::Selective &&
                        std::find(item.symbols.begin(), item.symbols.end(), f->name) == item.symbols.end()) {
                        continue;
                    }
                    const std::string qname = ns->name + "<->" + f->name;
                    // Module có sẵn (chuẩn): chỉ nạp hàm đã có thân native. Module người dùng: nạp mọi hàm proclaim.
                    if (funcs_.count(qname)) continue;
                    if (kShippedModules.count(item.module) && !kModuleBodyFuncs.count(qname)) continue;
                    qual_names_[f] = qname;
                    add_func(qname, f->params, f->return_type, f->body.get(), f);
                    funcs.push_back(f);
                }
            }
        }
    }

    const std::string& func_name(const ast::Node* s) {
        if (s == toplevel_node_) {
            static const std::string kMain = "main";
            return kMain;
        }
        auto q = qual_names_.find(s);
        if (q != qual_names_.end()) return q->second;
        return s->kind == ast::NodeKind::FuncDef ? static_cast<const ast::FuncDefNode*>(s)->name
                                                 : static_cast<const ast::GenesisDeclNode*>(s)->name;
    }

    static bool is_class_kind(const std::string& k) { return k == "genus" || k == "composaggregate"; }
    bool is_cls(const std::string& t) const { return classes_.count(t) > 0; }

    void register_class(ast::GenesisDeclNode* d, std::vector<ast::Node*>& funcs) {
        if (classes_.count(d->name)) fail(d, "lớp '" + d->name + "' bị khai báo trùng");
        ClassInfo ci;
        if (d->body && d->body->kind == ast::NodeKind::Block) {
            for (auto& m : static_cast<ast::BlockNode*>(d->body.get())->statements) {
                if (m->kind == ast::NodeKind::VarDecl) {
                    auto* fd = static_cast<ast::VarDeclNode*>(m.get());
                    std::string ft = norm_type(fd->type);
                    if (ft != "origin_integer32" && ft != "spatial_link_core_to origin_integer32") {
                        fail(m.get(), "trường '" + fd->name + "' kiểu '" + ft + "' chưa được hỗ trợ khi biên dịch native (chỉ origin_integer32, spatial_link_core_to origin_integer32)");
                    }
                    if (ci.index.count(fd->name)) fail(m.get(), "trường '" + fd->name + "' bị khai báo trùng");
                    ci.index[fd->name] = static_cast<int>(ci.fields.size());
                    ci.fields.push_back({fd->name, ft});
                    ci.off.push_back(ci.size);
                    ci.size += (ft == "origin_integer32") ? 8 : 16;
                } else if (m->kind == ast::NodeKind::GenesisDecl &&
                           static_cast<ast::GenesisDeclNode*>(m.get())->kind == "invoke") {
                    auto* md = static_cast<ast::GenesisDeclNode*>(m.get());
                    std::string key = d->name + "." + md->name;
                    add_func(key, md->params, md->return_type, md->body.get(), m.get());
                    qual_names_[m.get()] = key;
                    funcs.push_back(m.get());
                } else if (m->kind == ast::NodeKind::FuncDef) {
                    auto* md = static_cast<ast::FuncDefNode*>(m.get());
                    std::string key = d->name + "." + md->name;
                    add_func(key, md->params, md->return_type, md->body.get(), m.get());
                    qual_names_[m.get()] = key;
                    funcs.push_back(m.get());
                } else {
                    fail(m.get(), "thành phần này của lớp chưa được hỗ trợ khi biên dịch native");
                }
            }
        }
        classes_[d->name] = ci;
    }

    // Truy cập biến kiểu lớp (chỉ tên biến cục bộ hoặc tham số).
    Local* cls_var(ast::Node* obj, const std::string& what, ast::Node* at) {
        if (obj->kind != ast::NodeKind::Identifier) fail(at, what + " khi biên dịch native chỉ nhận tên một biến kiểu lớp");
        const std::string& name = static_cast<ast::IdentifierNode*>(obj)->name;
        Local* l = find_local(name);
        if (!l || !l->cls) fail(at, what + ": '" + name + "' không phải biến kiểu lớp");
        if (l->global) fail(at, "biến kiểu lớp toàn cục chưa hỗ trợ khi biên dịch native");
        return l;
    }
    // rax = địa chỉ khối trường: biến cục bộ dùng lea, tham số/self đọc con trỏ trong ô.
    void cls_base(const Local* l) {
        if (l->sptr) load_local(l->disp);
        else lea_local(l->disp);
    }
    int cls_field(const Local* l, const std::string& f, ast::Node* at, std::string& ft) {
        const ClassInfo& ci = classes_.at(l->type);
        auto it = ci.index.find(f);
        if (it == ci.index.end()) fail(at, "lớp '" + l->type + "' không có trường '" + f + "'");
        ft = ci.fields[static_cast<std::size_t>(it->second)].second;
        return ci.off[static_cast<std::size_t>(it->second)];  // trả về byte offset của trường
    }
    std::string field_read(ast::MemberExprNode* m) {
        Local* l = cls_var(m->object.get(), "truy cập trường", m);
        std::string ft;
        int off = cls_field(l, m->field, m, ft);
        cls_base(l);
        if (ft == "origin_integer32") {
            bytes({0x48, 0x63, 0x80});  // movsxd rax, dword [rax+disp32]
            a_.imm32(off);
        } else {
            bytes({0x48, 0x8B, 0x90});  // mov rdx, qword [rax+disp32+8] (mô tả, đọc trước khi ghi đè rax)
            a_.imm32(off + 8);
            bytes({0x48, 0x8B, 0x80});  // mov rax, qword [rax+disp32] (địa chỉ)
            a_.imm32(off);
        }
        return ft;
    }
    // Ghi trường: giá trị ở rax (và rdx nếu là con trỏ), đích [base + off].
    std::string field_write(ast::BinaryExprNode* b, ast::MemberExprNode* m) {
        Local* l = cls_var(m->object.get(), "ghi trường", m);
        std::string ft;
        int off = cls_field(l, m->field, m, ft);
        std::string rt = expr(b->right.get());
        if (!assignable(ft, rt)) fail(b, "không gán được kiểu '" + rt + "' cho trường '" + m->field + "' kiểu '" + ft + "'");
        if (ft == "origin_integer32") {
            bytes({0x50});                              // push rax (giá trị)
            cls_base(l);
            bytes({0x59});                              // pop rcx
            bytes({0x89, 0x88});                        // mov [rax+disp32], ecx
            a_.imm32(off);
            bytes({0x48, 0x89, 0xC8});                  // mov rax, rcx
            return ft;
        }
        // Con trỏ: lưu cả địa chỉ và mô tả. Con trỏ tới bộ nhớ của phạm vi trong không được sống lâu hơn lớp.
        int sd = stack_depth(b->right.get());
        if (sd > l->depth) {
            fail(b, "con trỏ tới biến hoặc mảng của phạm vi trong không được gán vào trường '" + m->field + "' của biến ở phạm vi ngoài");
        }
        l->stack_depth = std::max(l->stack_depth, sd);
        bytes({0x52});                                  // push rdx (mô tả)
        bytes({0x50});                                  // push rax (địa chỉ)
        cls_base(l);
        bytes({0x59});                                  // pop rcx (địa chỉ)
        bytes({0x5A});                                  // pop rdx (mô tả)
        bytes({0x48, 0x89, 0x88});                      // mov [rax+disp32], rcx
        a_.imm32(off);
        bytes({0x48, 0x89, 0x90});                      // mov [rax+disp32+8], rdx
        a_.imm32(off + 8);
        bytes({0x48, 0x89, 0xC8});                      // mov rax, rcx
        return ft;
    }
    // Đẩy một biến kiểu lớp làm đối số: địa chỉ khối trường (1 ô).
    void push_struct_arg(ast::FuncCallNode* c, std::size_t i, const std::string& pt) {
        ast::Node* arg = c->args[i].get();
        Local* l = cls_var(arg, "đối số kiểu lớp", arg);
        if (l->type != pt) fail(arg, "đối số " + std::to_string(i + 1) + " cần '" + pt + "', nhận '" + l->type + "'");
        cls_base(l);
        bytes({0x50});  // push rax
    }
    // Gọi method: receiver là ô đầu tiên (self), rồi các đối số.
    std::string method_call(ast::FuncCallNode* c) {
        Local* l = cls_var(c->receiver.get(), "gọi method", c);
        std::string key = l->type + "." + c->name;
        auto it = funcs_.find(key);
        if (it == funcs_.end()) fail(c, "method '" + c->name + "' của lớp '" + l->type + "' chưa được hỗ trợ khi biên dịch native");
        const Func& f = it->second;
        if (c->args.size() + 1 != f.params.size()) {
            fail(c, "method '" + c->name + "' cần " + std::to_string(f.params.size() - 1) + " đối số, nhận " + std::to_string(c->args.size()));
        }
        std::size_t slots = 1;
        cls_base(l);
        bytes({0x50});  // push self
        for (std::size_t i = 0; i < c->args.size(); ++i) {
            std::string pt = norm_type(f.params[i + 1].second);
            if (is_arr(pt)) {
                push_array_arg(c, i);
                slots += 2;
                continue;
            }
            if (is_cls(pt)) {
                push_struct_arg(c, i, pt);
                slots += 1;
                continue;
            }
            std::string t = expr_to(c->args[i].get(), pt);
            if (!conv_lit(c->args[i].get(), pt, t) && !assignable(pt, t)) fail(c, "đối số " + std::to_string(i + 2) + " của '" + key + "' cần '" + pt + "', nhận '" + t + "'");
            push_val(t);
            slots += is_pair(pt) ? 2 : 1;
        }
        a_.call(f.label);
        bytes({0x48, 0x81, 0xC4});  // add rsp, 8*slots
        a_.imm32(static_cast<std::int32_t>(8 * slots));
        return f.ret;
    }

    void gen_function(ast::Node* s) {
        const Func& f = funcs_[func_name(s)];
        ast::Node* body = nullptr;
        if (s == toplevel_node_) {
            body = nullptr;  // thân là toplevel_stmts_
        } else {
            body = s->kind == ast::NodeKind::FuncDef ? static_cast<ast::FuncDefNode*>(s)->body.get()
                                                     : static_cast<ast::GenesisDeclNode*>(s)->body.get();
        }
        cur_line_ = s->line;
        a_.bind(f.label);
        bytes({0x55});                    // push rbp
        bytes({0x48, 0x89, 0xE5});        // mov rbp, rsp
        bytes({0x48, 0x81, 0xEC});        // sub rsp, frame (vá sau)
        std::size_t frame_at = a_.code.size();
        a_.imm32(0);

        scopes_.assign(1, {});
        slots_ = 0;
        max_slots_ = 0;
        loops_.clear();
        cur_ret_ = f.ret;
        cur_ret_len_ = 0;
        ret_save_disp_ = 0;
        if (norm_type(f.ret) == "array[origin_integer32]") {
            cur_ret_len_ = array_ret_len(func_name(s), s);
            if (cur_ret_len_ > 0) {
                slots_ += 1;
                if (slots_ > max_slots_) max_slots_ = slots_;
                ret_save_disp_ = -8L * slots_;
                a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(ret_dst_bss()));  // mov rax, [rip+ret_dst]
                store_local(ret_save_disp_);
            }
        }
        if (f.ret != "nihility" && norm_type(f.ret) != "array[origin_integer32]") check_type(s, f.ret);

        // Tham số: caller đẩy theo thứ tự, nên tham số i nằm ở rbp + 16 + 8*(n-1-i).
        // Tham số đứng sau nằm thấp hơn. Mảng array[i32] chiếm 2 ô: con trỏ tới phần tử
        // (đẩy trước, nằm cao hơn) và độ dài (đẩy sau, nằm thấp hơn).
        long after = 0;
        for (std::size_t i = f.params.size(); i-- > 0;) {
            std::string t = norm_type(f.params[i].second);
            if (is_arr(t)) {
                Local l{16 + 8 * after + 8, t};
                l.dyn = true;
                l.len_disp = 16 + 8 * after;
                // Mô tả {lo = con trỏ phần tử, hi = lo + 4*len} trong khung hàm này.
                slots_ += 2;
                if (slots_ > max_slots_) max_slots_ = slots_;
                long d = -8L * slots_;
                load_local(l.disp);                                    // rax = con trỏ phần tử
                store_local(d);                                        // lo
                bytes({0x48, 0x8B, 0x8D});                             // mov rcx, [rbp+len]
                a_.imm32(static_cast<std::int32_t>(l.len_disp));
                bytes({0x48, 0x8D, 0x04, static_cast<std::uint8_t>(arr_esz(t) == 8 ? 0xC8 : 0x88)});  // lea rax, [rax+rcx*esz]
                store_local(d + 8);                                    // hi
                l.desc = d;
                scopes_.back()[f.params[i].first] = with_depth(l);
                after += 2;
            } else if (is_pair(t)) {
                // Con trỏ / Option / Result: ô đầu ở disp, ô sau ở disp+8 (caller đẩy rdx trước, rax sau).
                check_type(s, t);
                scopes_.back()[f.params[i].first] = with_depth(Local{16 + 8 * after, t});
                after += 2;
            } else {
                check_type(s, t);
                Local pl{16 + 8 * after, t};
                pl.cls = is_cls(t);
                pl.sptr = pl.cls;
                scopes_.back()[f.params[i].first] = with_depth(pl);
                after += 1;
            }
        }

        if (s == toplevel_node_) {
            for (ast::Node* t : toplevel_stmts_) stmt(t);
        } else if (body) {
            stmt(body);
        }

        bytes({0x31, 0xC0});  // xor eax, eax (trả 0 nếu không return)
        bytes({0x31, 0xD2});  // xor edx, edx (mô tả con trỏ = 0)
        epilogue();

        long frame = (8L * max_slots_ + 15) & ~15L;
        if (frame > kMaxFrameBytes) {
            fail(s, "khung của hàm '" + func_name(s) + "' là " + std::to_string(frame) + " byte, vượt giới hạn " +
                        std::to_string(kMaxFrameBytes) + " byte khi biên dịch native (giảm số biến cục bộ hoặc độ dài mảng)");
        }
        a_.patch32(frame_at, static_cast<std::int32_t>(frame));
        scopes_.clear();
    }

    // ----------------------------------------------------------- lệnh ----

    void stmt(ast::Node* n) {
        cur_line_ = n->line;
        switch (n->kind) {
            case ast::NodeKind::Block: {
                scopes_.emplace_back();
                for (auto& st : static_cast<ast::BlockNode*>(n)->statements) stmt(st.get());
                scopes_.pop_back();
                break;
            }
            case ast::NodeKind::VarDecl: {
                auto* d = static_cast<ast::VarDeclNode*>(n);
                declare(n, d->name, d->type, d->initializer.get());
                break;
            }
            case ast::NodeKind::GenesisDecl: {
                auto* d = static_cast<ast::GenesisDeclNode*>(n);
                if (d->kind != "vessel_of_creation") fail(n, "khai báo '" + d->kind + "' trong thân hàm chưa được hỗ trợ khi biên dịch native");
                declare(n, d->name, d->return_type, d->body.get());
                break;
            }
            case ast::NodeKind::ReturnStmt: {
                auto* r = static_cast<ast::ReturnStmtNode*>(n);
                if (norm_type(cur_ret_) == "array[origin_integer32]") {
                    if (!r->value) fail(n, "hàm trả về mảng phải có giá trị trả về");
                    array_return(r->value.get());
                } else if (r->value) {
                    if (is_ptr(cur_ret_) && stack_depth(r->value.get()) >= 0) {
                        fail(n, "không được trả về con trỏ tới biến cục bộ hoặc phần tử mảng cục bộ");
                    }
                    std::string rt = expr_to(r->value.get(), cur_ret_);
                    if ((is_flt(cur_ret_) || is_flt(rt)) && !conv_lit(r->value.get(), cur_ret_, rt) && cur_ret_ != rt)
                        fail(n, "trả về '" + rt + "' từ hàm kiểu '" + cur_ret_ + "'");
                } else {
                    bytes({0x31, 0xC0});
                    bytes({0x31, 0xD2});
                }
                epilogue();
                break;
            }
            case ast::NodeKind::IfStmt:
                if_stmt(static_cast<ast::IfStmtNode*>(n));
                break;
            case ast::NodeKind::WhileStmt: {
                auto* w = static_cast<ast::WhileStmtNode*>(n);
                int top = a_.new_label();
                int end = a_.new_label();
                a_.bind(top);
                cond_jump_if_false(w->condition.get(), end);
                loops_.push_back({end, top});
                stmt(w->body.get());
                loops_.pop_back();
                a_.jmp(top);
                a_.bind(end);
                break;
            }
            case ast::NodeKind::ForStmt:
                for_stmt(static_cast<ast::ForStmtNode*>(n));
                break;
            case ast::NodeKind::SwitchStmt:
                switch_stmt(static_cast<ast::SwitchStmtNode*>(n));
                break;
            case ast::NodeKind::BreakStmt:
                if (loops_.empty()) fail(n, "'break' ngoài vòng lặp");
                a_.jmp(loops_.back().first);
                break;
            case ast::NodeKind::ContinueStmt: {
                int target = -1;
                for (auto it = loops_.rbegin(); it != loops_.rend(); ++it) {
                    if (it->second >= 0) { target = it->second; break; }
                }
                if (target < 0) fail(n, "'continue' ngoài vòng lặp");
                a_.jmp(target);
                break;
            }
            case ast::NodeKind::ExprStmt: {
                auto* e = static_cast<ast::ExprStmtNode*>(n);
                if (e->expression) expr(e->expression.get());
                break;
            }
            case ast::NodeKind::BinaryExpr:
            case ast::NodeKind::FuncCall:
            case ast::NodeKind::UnaryExpr:
                expr(n);
                break;
            case ast::NodeKind::SanctionBlock:
                break;  // khai báo toán tử, không sinh mã (giống VM)
            case ast::NodeKind::InitializeHeavenStmt: {
                // Giống VM: in thông báo rồi dừng toàn bộ chương trình với mã 0.
                write_text("[Initialize_Heaven] Runtime reset complete (dragonoid values preserved)\n");
                bytes({0x31, 0xFF});        // xor edi, edi
                emit_exit_flush();
                sys_nr(Sys::Exit);  // mov eax, 60 (exit)
                sys_insn(Sys::Exit);        // syscall
                break;
            }
            default:
                fail(n, "câu lệnh này chưa được hỗ trợ khi biên dịch native");
        }
    }

    // Trả về mảng: rax = con trỏ tới phần tử, rdx = độ dài.
    // Mảng cục bộ literal được sao chép vào đích của bên gọi (ô khung ret_save_disp_); mảng toàn cục trả về con trỏ.
    void array_return(ast::Node* v) {
        if (v->kind == ast::NodeKind::Identifier) {
            Local* l = find_local(static_cast<ast::IdentifierNode*>(v)->name);
            if (!l || l->type != "array[origin_integer32]") fail(v, "trả về mảng: '" + static_cast<ast::IdentifierNode*>(v)->name + "' không phải mảng");
            if (l->global) {
                if (cur_ret_len_ != 0) fail(v, "hàm trả về mảng cục bộ thì mọi lần return phải trả về mảng cục bộ cùng độ dài");
                a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(l->disp));  // lea rax, [rip+arr]
                bytes({0xBA});                                                      // mov edx, len
                a_.imm32(static_cast<std::int32_t>(l->len));
                return;
            }
            if (l->dyn || l->len < 0) fail(v, "chỉ trả về mảng cục bộ khai báo bằng literal [..] khi biên dịch native");
            if (cur_ret_len_ != l->len) {
                fail(v, "mảng trả về có " + std::to_string(l->len) + " phần tử, khác độ dài các lần trả về khác của hàm (" + std::to_string(cur_ret_len_) + ")");
            }
            load_local(ret_save_disp_);  // rax = đích của bên gọi
            for (long k = 0; k < l->len; ++k) {
                bytes({0x8B, 0x8D});  // mov ecx, [rbp+disp32]
                a_.imm32(static_cast<std::int32_t>(l->disp + 4 * k));
                bytes({0x89, 0x88});  // mov [rax+disp32], ecx
                a_.imm32(static_cast<std::int32_t>(4 * k));
            }
            bytes({0xBA});  // mov edx, len
            a_.imm32(static_cast<std::int32_t>(l->len));
            return;
        }
        if (v->kind == ast::NodeKind::FuncCall) {
            // Chuyển tiếp: lời gọi nhận cùng đích của hàm này.
            if (cur_ret_len_ > 0) pending_dst_ = PendingDst{true, true, ret_save_disp_};
            std::string t = expr(v);
            pending_dst_ = PendingDst{};
            if (t != "array[origin_integer32]") fail(v, "trả về mảng cần lời gọi hàm trả về mảng, nhận '" + t + "'");
            return;
        }
        fail(v, "trả về mảng khi biên dịch native chỉ nhận mảng toàn cục, mảng cục bộ literal hoặc lời gọi hàm trả về mảng");
    }

    // Mô tả {lo = con trỏ phần tử, hi = lo + 4*len} cho mảng động (ô base và len_disp trong khung).
    long make_array_desc(long base, long len_disp) {
        slots_ += 2;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long d = -8L * slots_;
        load_local(base);
        store_local(d);
        bytes({0x48, 0x8B, 0x8D});  // mov rcx, [rbp+len]
        a_.imm32(static_cast<std::int32_t>(len_disp));
        bytes({0x48, 0x8D, 0x04, 0x88});  // lea rax, [rax+rcx*4]
        store_local(d + 8);
        return d;
    }

    // establish origin_integer32[] b = f(); với f trả về mảng: b là mảng động (ptr + len từ lời gọi).
    // Lời gọi hàm trả về mảng làm giá trị tạm (cardinality(f()), g(f())): cấp ô khung làm đích,
    // sau đó rax = con trỏ, rdx = độ dài. Cùng cơ chế với khai báo establish ... = f(...).
    void eval_array_call(ast::Node* arg) {
        auto* fc = static_cast<ast::FuncCallNode*>(arg);
        const std::string cn = fc->qualified_name.empty() ? fc->name : fc->qualified_name;
        auto it = funcs_.find(cn);
        if (fc->receiver || it == funcs_.end() || norm_type(it->second.ret) != "array[origin_integer32]") {
            fail(arg, "biểu thức mảng khi biên dịch native chỉ nhận lời gọi hàm trả về array[origin_integer32]");
        }
        PendingDst pd;
        long L = array_ret_len(cn, arg);
        if (L > 0) {
            slots_ += static_cast<int>((4 * L + 7) / 8);
            if (slots_ > max_slots_) max_slots_ = slots_;
            pd = PendingDst{true, false, -8L * slots_};
        }
        pending_dst_ = pd;
        std::string t = expr(arg);  // rax = ptr, rdx = len
        pending_dst_ = PendingDst{};
        if (t != "array[origin_integer32]") fail(arg, "không dùng được kiểu '" + t + "' như mảng array[origin_integer32]");
    }

    void declare_array_from_call(ast::Node* n, const std::string& name, ast::Node* init) {
        // Hàm trả về mảng cục bộ theo giá trị: cấp L phần tử trong khung này làm đích.
        PendingDst pd;
        if (init->kind == ast::NodeKind::FuncCall) {
            auto* fc = static_cast<ast::FuncCallNode*>(init);
            std::string cn = fc->qualified_name.empty() ? fc->name : fc->qualified_name;
            long L = (!fc->receiver && funcs_.count(cn)) ? array_ret_len(cn, init) : 0;
            if (L > 0) {
                slots_ += static_cast<int>((4 * L + 7) / 8);
                if (slots_ > max_slots_) max_slots_ = slots_;
                pd = PendingDst{true, false, -8L * slots_};
            }
        }
        pending_dst_ = pd;
        std::string t = expr(init);  // rax = ptr, rdx = len
        pending_dst_ = PendingDst{};
        if (t != "array[origin_integer32]") fail(n, "không gán được kiểu '" + t + "' cho mảng array[origin_integer32]");
        slots_ += 2;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long base = -8L * slots_;
        long len_disp = base + 8;
        store_local(base);
        store_local_rdx(len_disp);
        Local l{base, "array[origin_integer32]"};
        l.dyn = true;
        l.len_disp = len_disp;
        l.desc = make_array_desc(base, len_disp);
        scopes_.back()[name] = with_depth(l);
    }

    // Mảng cục bộ array[i32]: khởi tạo bằng literal [..] (độ dài cố định), nằm trên khung hàm.
    // Biến cục bộ kiểu lớp: khối trường i32 trong khung, khởi tạo bằng Lớp(a, b, ...) đúng thứ tự trường.
    void declare_cls(ast::Node* n, const std::string& name, const std::string& type_str, ast::Node* init) {
        const ClassInfo& ci = classes_.at(type_str);
        if (!init || init->kind != ast::NodeKind::FuncCall) {
            fail(n, "biến kiểu lớp '" + type_str + "' khi biên dịch native phải khởi tạo bằng " + type_str + "(...)");
        }
        auto* c = static_cast<ast::FuncCallNode*>(init);
        if (!c->qualified_name.empty() || c->receiver || c->name != type_str) {
            fail(n, "biến kiểu '" + type_str + "' chỉ khởi tạo được bằng " + type_str + "(...) khi biên dịch native");
        }
        if (c->args.size() != ci.fields.size()) {
            fail(n, "hàm dựng '" + type_str + "' cần " + std::to_string(ci.fields.size()) + " đối số, nhận " + std::to_string(c->args.size()));
        }
        long nslots = (static_cast<long>(ci.size) + 7) / 8;  // tổng kích thước khối lớp theo ô 8 byte
        slots_ += static_cast<int>(nslots);
        if (slots_ > max_slots_) max_slots_ = slots_;
        long disp = -8L * slots_;
        int sd_all = -1;
        for (std::size_t i = 0; i < c->args.size(); ++i) {
            std::string t = expr(c->args[i].get());
            if (!assignable(ci.fields[i].second, t)) {
                fail(n, "đối số " + std::to_string(i + 1) + " của '" + type_str + "' cần '" + ci.fields[i].second + "', nhận '" + t + "'");
            }
            std::int32_t fo = static_cast<std::int32_t>(disp + ci.off[i]);
            if (ci.fields[i].second == "origin_integer32") {
                bytes({0x89, 0x85});  // mov [rbp+disp32], eax
                a_.imm32(fo);
            } else {
                sd_all = std::max(sd_all, stack_depth(c->args[i].get()));
                bytes({0x48, 0x89, 0x85});  // mov [rbp+disp32], rax (địa chỉ)
                a_.imm32(fo);
                bytes({0x48, 0x89, 0x95});  // mov [rbp+disp32+8], rdx (mô tả)
                a_.imm32(fo + 8);
            }
        }
        Local l{disp, type_str};
        l.cls = true;
        l.stack_depth = sd_all;
        scopes_.back()[name] = with_depth(l);
    }

    // Mảng cục bộ array[origin_integer64] (chỉ literal): mỗi phần tử 8 byte.
    void declare_array64(ast::Node* n, const std::string& name, ast::Node* init) {
        if (!init || init->kind != ast::NodeKind::ArrayLit) {
            fail(n, "mảng array[origin_integer64] khi biên dịch native phải khởi tạo bằng literal [..]");
        }
        auto* lit = static_cast<ast::ArrayLitNode*>(init);
        long len = static_cast<long>(lit->elements.size());
        check_array_len(n, len);
        slots_ += static_cast<int>(len);
        if (slots_ > max_slots_) max_slots_ = slots_;
        long disp = -8L * slots_;
        for (long i = 0; i < len; ++i) {
            std::string et = expr(lit->elements[static_cast<std::size_t>(i)].get());
            if (!assignable("origin_integer64", et)) fail(n, "phần tử mảng cần origin_integer64, nhận '" + et + "'");
            bytes({0x48, 0x89, 0x85});  // mov [rbp+disp32], rax
            a_.imm32(static_cast<std::int32_t>(disp + 8 * i));
        }
        Local l{disp, "array[origin_integer64]"};
        l.len = len;
        slots_ += 2;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long d = -8L * slots_;
        lea_local(disp);
        store_local(d);
        lea_local(disp + 8 * len);
        store_local(d + 8);
        l.desc = d;
        scopes_.back()[name] = with_depth(l);
    }

    void declare_array(ast::Node* n, const std::string& name, ast::Node* init) {
        if (init && init->kind == ast::NodeKind::FuncCall) {
            declare_array_from_call(n, name, init);
            return;
        }
        if (!init || init->kind != ast::NodeKind::ArrayLit) {
            fail(n, "mảng array[origin_integer32] khi biên dịch native phải khởi tạo bằng literal [..] hoặc lời gọi hàm trả về mảng");
        }
        auto* lit = static_cast<ast::ArrayLitNode*>(init);
        long len = static_cast<long>(lit->elements.size());
        check_array_len(n, len);
        long slots = (4 * len + 7) / 8;
        slots_ += static_cast<int>(slots);
        if (slots_ > max_slots_) max_slots_ = slots_;
        long disp = -8L * slots_;
        for (long i = 0; i < len; ++i) {
            std::string et = expr(lit->elements[static_cast<std::size_t>(i)].get());
            if (!assignable("origin_integer32", et)) fail(n, "phần tử mảng cần origin_integer32, nhận '" + et + "'");
            bytes({0x89, 0x85});  // mov [rbp+disp32], eax
            a_.imm32(static_cast<std::int32_t>(disp + 4 * i));
        }
        Local l{disp, "array[origin_integer32]"};
        l.len = len;
        // Mô tả {lo, hi} của mảng nằm trong 2 ô khung ngay sau mảng.
        slots_ += 2;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long d = -8L * slots_;
        lea_local(disp);
        store_local(d);
        lea_local(disp + 4 * len);
        store_local(d + 8);
        l.desc = d;
        scopes_.back()[name] = with_depth(l);
    }

    // Con trỏ toàn cục chỉ nhận địa chỉ phần tử của mảng toàn cục, hoặc con trỏ toàn cục khác
    // (cộng/trừ số nguyên). Các nguồn này trỏ vào BSS, không cấp phát và không cần free.
    bool global_ptr_src_ok(ast::Node* n) {
        if (!n) return false;
        auto addr_of_global_elem = [&](ast::Node* operand) {
            if (!operand || operand->kind != ast::NodeKind::IndexExpr) return false;
            auto* ix = static_cast<ast::IndexExprNode*>(operand);
            if (ix->object->kind != ast::NodeKind::Identifier) return false;
            Local* l = find_local(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
            return l && l->global && l->type == "array[origin_integer32]";
        };
        auto addr_of_global_scalar = [&](ast::Node* operand) {
            if (!operand || operand->kind != ast::NodeKind::Identifier) return false;
            Local* l = find_local(static_cast<ast::IdentifierNode*>(operand)->name);
            return l && l->global && l->type == "origin_integer32" && l->desc >= 0;
        };
        switch (n->kind) {
            case ast::NodeKind::AddressOfExpr: {
                auto* ao = static_cast<ast::AddressOfExprNode*>(n);
                return addr_of_global_elem(ao->operand.get()) || addr_of_global_scalar(ao->operand.get());
            }
            case ast::NodeKind::UnaryExpr: {
                auto* u = static_cast<ast::UnaryExprNode*>(n);
                return u->op == ast::UnaryOp::AddressOf &&
                       (addr_of_global_elem(u->operand.get()) || addr_of_global_scalar(u->operand.get()));
            }
            case ast::NodeKind::Identifier: {
                Local* l = find_local(static_cast<ast::IdentifierNode*>(n)->name);
                return l && l->global && is_ptr(l->type);
            }
            case ast::NodeKind::BinaryExpr: {
                auto* b = static_cast<ast::BinaryExprNode*>(n);
                return (b->op == ast::BinaryOp::Add || b->op == ast::BinaryOp::Sub) && global_ptr_src_ok(b->left.get());
            }
            default:
                return false;
        }
    }

    // Địa chỉ phần tử mảng cục bộ: rax = &a[i] (đã kiểm tra biên). Làm hỏng rdx.
    std::string index_addr(ast::Node* n, ast::IndexExprNode* ix) {
        const bool ok64 = allow64_;
        allow64_ = false;
        if (ix->object->kind != ast::NodeKind::Identifier) fail(n, "chỉ index được mảng cục bộ khi biên dịch native");
        Local* l = find_local(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
        if (!l || !is_arr(l->type)) fail(n, "chỉ index được mảng array[origin_integer32] khi biên dịch native");
        std::string it = expr(ix->index.get());
        if (!is_int(it)) fail(n, "chỉ số mảng phải là số nguyên, nhận '" + it + "'");
        bytes({0x48, 0x89, 0xC2});                       // mov rdx, rax
        if (l->dyn) {
            bytes({0x48, 0x8B, 0x8D});                   // mov rcx, [rbp+len]
            a_.imm32(static_cast<std::int32_t>(l->len_disp));
            bytes({0x48, 0x39, 0xCA});                   // cmp rdx, rcx
        } else {
            bytes({0x48, 0x81, 0xFA});                   // cmp rdx, len
            a_.imm32(static_cast<std::int32_t>(l->len));
        }
        int ok = a_.new_label();
        a_.jcc(0x82, ok);                                // jb: chỉ số không âm và < len
        if (!l->dyn) {
            bytes({0x48, 0xC7, 0xC1});                   // mov rcx, len
            a_.imm32(static_cast<std::int32_t>(l->len));
        }
        bytes({0x48, 0x89, 0xD0});                       // mov rax, rdx (chỉ số)
        die_index("runtime error: index ", " out of bounds for array of length ");
        a_.bind(ok);
        if (l->global) {
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(l->disp));  // lea rax, [rip+bss]
        } else if (l->dyn) {
            bytes({0x48, 0x8B, 0x85});                   // mov rax, [rbp+base] (con trỏ tham số)
            a_.imm32(static_cast<std::int32_t>(l->disp));
        } else {
            lea_local(l->disp);                          // lea rax, [rbp+disp32]
        }
        if (arr_esz(l->type) == 8 && !ok64) {
            fail(n, "phần tử array[origin_integer64] chỉ đọc hoặc ghi đơn giản được khi biên dịch native");
        }
        bytes({0x48, 0x8D, 0x04, static_cast<std::uint8_t>(arr_esz(l->type) == 8 ? 0xD0 : 0x90)});  // lea rax, [rax+rdx*esz]
        if (l->global) {
            a_.rip_bss({0x48, 0x8D, 0x15}, static_cast<std::size_t>(l->desc));  // lea rdx, [rip+desc]
        } else {
            lea_local_rdx(l->desc);
        }
        return arr_elem(l->type);
    }

    // Khai báo biến cục bộ mới trong scope hiện tại (cho biến ẩn của for/switch).
    Local new_slot(const std::string& name, const std::string& type) {
        ++slots_;
        if (slots_ > max_slots_) max_slots_ = slots_;
        Local l{-8L * slots_, type};
        scopes_.back()[name] = with_depth(l);
        return l;
    }

    // Khởi tạo một biến toàn cục (chạy trong _start, trước main).
    void emit_global_init(ast::Node* g) {
        std::string name, decl_type;
        ast::Node* init = nullptr;
        if (g->kind == ast::NodeKind::VarDecl) {
            auto* d = static_cast<ast::VarDeclNode*>(g);
            name = d->name; decl_type = d->type; init = d->initializer.get();
        } else {
            auto* d = static_cast<ast::GenesisDeclNode*>(g);
            name = d->name; decl_type = d->return_type; init = d->body.get();
        }
        cur_line_ = g->line;
        if (globals_.count(name)) fail(g, "biến toàn cục '" + name + "' bị khai báo trùng");
        if (init && init->kind == ast::NodeKind::ArrayLit) {
            // Mảng toàn cục nằm thẳng trong BSS; phần tử được ghi lúc khởi tạo trong _start.
            if (!decl_type.empty() && decl_type != "array[origin_integer32]") fail(g, "mảng literal chỉ khởi tạo được array[origin_integer32]");
            auto* lit = static_cast<ast::ArrayLitNode*>(init);
            long len = static_cast<long>(lit->elements.size());
            check_array_len(g, len);
            long off = bss_next_;
            bss_next_ += (4 * len + 7) & ~7L;
            long desc_off = bss_next_;
            bss_next_ += 16;
            bss_size_ = bss_next_;
            check_static_bytes(g);
            Local arr{off, "array[origin_integer32]", true, len};
            arr.desc = desc_off;
            globals_[name] = arr;
            for (long k = 0; k < len; ++k) {
                std::string et = expr(lit->elements[static_cast<std::size_t>(k)].get());
                if (!assignable("origin_integer32", et)) fail(g, "phần tử mảng cần origin_integer32, nhận '" + et + "'");
                a_.rip_bss({0x89, 0x05}, static_cast<std::size_t>(off + 4 * k));  // mov [rip+bss], eax
            }
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(off));           // lea rax, [rip+arr]
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(desc_off));      // lo
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(off + 4 * len)); // lea rax, [rip+hi]
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(desc_off + 8));  // hi
            return;
        }
        if (decl_type == "array[origin_integer32]") {
            fail(g, "biến toàn cục kiểu mảng chưa hỗ trợ khi biên dịch native (chỉ mảng literal)");
        }
        if (is_str(norm_type(decl_type))) {
            fail(g, "biến toàn cục kiểu chuỗi chưa hỗ trợ khi biên dịch native");
        }
        // bond T toàn cục: tham chiếu lưu như con trỏ (phải khởi tạo bằng địa chỉ), đọc/ghi tự giải tham chiếu.
        bool global_bond = decl_type.rfind("bond ", 0) == 0;
        if (global_bond) {
            if (!init) fail(g, "tham chiếu 'bond' phải được khởi tạo bằng địa chỉ");
            decl_type = "spatial_link_core_to " + decl_type.substr(5);
        }
        if (is_opt(norm_type(decl_type))) {
            // Option/Result toàn cục: 2 ô BSS (giá trị, nhãn) như biến cục bộ cặp.
            if (!init) fail(g, "biến toàn cục kiểu Option/Result cần khởi tạo khi biên dịch native");
            std::string it = expr(init);
            if (it == "nihility") fail(g, "không thể gán kết quả của hàm không trả về");
            if (!assignable(norm_type(decl_type), it)) fail(g, "không gán được kiểu " + it + " cho '" + name + "' kiểu " + decl_type);
            std::string ot = norm_type(decl_type);
            check_type(g, ot);
            long off = bss_next_;
            bss_next_ += 16;
            bss_size_ = bss_next_;
            check_static_bytes(g);
            globals_[name] = Local{off, ot, true};
            store_var(&globals_[name]);
            return;
        }
        if (is_ptr(norm_type(decl_type))) {
            if (init && !global_ptr_src_ok(init)) {
                fail(g, "con trỏ toàn cục khi biên dịch native chỉ nhận địa chỉ phần tử của mảng toàn cục "
                        "hoặc con trỏ toàn cục khác (không sở hữu bộ nhớ)");
            }
            if (init) {
                std::string it = expr(init);
                if (it != "spatial_link_core_to origin_integer32") fail(g, "con trỏ toàn cục cần 'spatial_link_core_to origin_integer32', nhận '" + it + "'");
            } else {
                mov_rax_imm(0);
                bytes({0x31, 0xD2});  // xor edx, edx
            }
            long off = bss_next_;
            bss_next_ += 16;  // addr + mô tả
            bss_size_ = bss_next_;
            globals_[name] = Local{off, "spatial_link_core_to origin_integer32", true};
            globals_[name].bond = global_bond;
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(off));
            a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(off + 8));
            return;
        }
        std::string t = decl_type;
        if (init) {
            std::string it = expr_to(init, t.empty() ? std::string() : norm_type(t));
            check_u32_lit(init, t.empty() ? it : t);
            if (!t.empty() && norm_type(t) == "origin_integer32" && is_u32(it)) movsxd_eax();  // u32 → i32
            if (it == "nihility") fail(g, "không thể gán kết quả của hàm không trả về");
            if (is_ptr(it)) fail(g, "biến toàn cục kiểu con trỏ chưa hỗ trợ khi biên dịch native");
            if (t.empty()) {
                t = it;
            } else if (!assignable(norm_type(t), it)) {
                fail(g, "không gán được kiểu " + it + " cho '" + name + "' kiểu " + t);
            }
        } else {
            mov_rax_imm(0);
        }
        t = norm_type(t);
        check_type(g, t);
        long off = bss_next_;
        bss_next_ += 8;
        bss_size_ = bss_next_;
        Local l{off, t, true};
        globals_[name] = l;
        store_var(&globals_[name]);
        if (t == "origin_integer32") {
            // Ô mô tả {lo = &g, hi = &g + 4} cho '&g' (con trỏ không sở hữu tới biến toàn cục).
            long desc = bss_next_;
            bss_next_ += 16;
            bss_size_ = bss_next_;
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(off));           // lea rax, [rip+g]
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(desc));          // lo
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(off + 4));       // lea rax, [rip+g+4]
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(desc + 8));      // hi
            globals_[name].desc = desc;
        }
    }

    // traverse x belong arr: x là giá trị phần tử của mảng array[origin_integer32] (lặp theo chỉ số 0..len-1).
    // Chỉ số luôn nằm trong biên nên không kiểm tra lại; phần tử đọc trực tiếp: [base + idx*4].
    void array_for_stmt(ast::ForStmtNode* f) {
        const std::string an = static_cast<ast::IdentifierNode*>(f->bound.get())->name;
        Local* al = find_local(an);
        if (!al || !is_arr(al->type)) fail(f, "traverse x belong chỉ nhận mảng array[origin_integer32] hoặc domain_span(n)");
        if (arr_esz(al->type) == 8) fail(f, "traverse trên mảng array[origin_integer64] chưa hỗ trợ khi biên dịch native");
        const Local arr = *al;
        scopes_.emplace_back();
        if (arr.dyn) {
            bytes({0x48, 0x8B, 0x85});                   // mov rax, [rbp+len]
            a_.imm32(static_cast<std::int32_t>(arr.len_disp));
        } else {
            mov_rax_imm(arr.len);
        }
        Local bound = new_slot("#for_bound" + std::to_string(hidden_id_++), "origin_integer32");
        store_local(bound.disp);
        Local idx = new_slot("#for_idx" + std::to_string(hidden_id_++), "origin_integer32");
        mov_rax_imm(0);
        store_local(idx.disp);
        Local it = new_slot(f->iterator, "origin_integer32");

        int top = a_.new_label();
        int cont = a_.new_label();
        int end = a_.new_label();
        a_.bind(top);
        load_local(idx.disp);
        bytes({0x48, 0x8B, 0x8D});  // mov rcx, [rbp+bound]
        a_.imm32(static_cast<std::int32_t>(bound.disp));
        bytes({0x48, 0x39, 0xC8});  // cmp rax, rcx
        a_.jcc(0x8D, end);          // jge
        if (arr.global) {
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(arr.disp));  // lea rax, [rip+bss]
        } else if (arr.dyn) {
            bytes({0x48, 0x8B, 0x85});  // mov rax, [rbp+base] (con trỏ tham số)
            a_.imm32(static_cast<std::int32_t>(arr.disp));
        } else {
            lea_local(arr.disp);        // lea rax, [rbp+disp]
        }
        bytes({0x48, 0x8B, 0x8D});      // mov rcx, [rbp+idx]
        a_.imm32(static_cast<std::int32_t>(idx.disp));
        bytes({0x48, 0x63, 0x04, 0x88});  // movsxd rax, dword [rax+rcx*4]
        store_local(it.disp);
        loops_.push_back({end, cont});
        stmt(f->body.get());
        loops_.pop_back();
        a_.bind(cont);
        load_local(idx.disp);
        bytes({0x48, 0x83, 0xC0, 0x01});  // add rax, 1
        store_local(idx.disp);
        a_.jmp(top);
        a_.bind(end);
        scopes_.pop_back();
    }

    void for_stmt(ast::ForStmtNode* f) {
        if (f->bound && f->bound->kind == ast::NodeKind::Identifier) {
            array_for_stmt(f);
            return;
        }
        ast::FuncCallNode* call = nullptr;
        if (f->bound && f->bound->kind == ast::NodeKind::FuncCall) {
            call = static_cast<ast::FuncCallNode*>(f->bound.get());
        }
        if (!call || call->name != "domain_span" || call->args.size() < 1 || call->args.size() > 2) {
            fail(f, "vòng traverse khi biên dịch native chỉ hỗ trợ domain_span(n), domain_span(lo, hi) hoặc traverse x belong arr");
        }
        scopes_.emplace_back();
        // domain_span(n): dãy 0..n-1; domain_span(lo, hi): dãy lo..hi-1. Vế lo được tính trước vế hi.
        long lo_disp = 0;
        if (call->args.size() == 2) {
            std::string lt = expr(call->args[0].get());
            if (!is_int(lt)) fail(f, "domain_span() cần số nguyên, nhận '" + lt + "'");
            Local lo = new_slot("#for_lo" + std::to_string(hidden_id_++), "origin_integer32");
            store_local(lo.disp);
            lo_disp = lo.disp;
        }
        ast::Node* hi_node = call->args.back().get();
        std::string bt = expr(hi_node);
        if (!is_int(bt)) fail(f, "domain_span() cần số nguyên, nhận '" + bt + "'");
        Local bound = new_slot("#for_bound" + std::to_string(hidden_id_++), "origin_integer32");
        store_local(bound.disp);
        Local it = new_slot(f->iterator, "origin_integer32");
        if (lo_disp != 0) {
            load_local(lo_disp);
        } else {
            mov_rax_imm(0);
        }
        store_local(it.disp);

        int top = a_.new_label();
        int cont = a_.new_label();
        int end = a_.new_label();
        a_.bind(top);
        load_local(it.disp);
        bytes({0x48, 0x8B, 0x8D});  // mov rcx, [rbp+bound]
        a_.imm32(static_cast<std::int32_t>(bound.disp));
        bytes({0x48, 0x39, 0xC8});  // cmp rax, rcx
        a_.jcc(0x8D, end);          // jge
        loops_.push_back({end, cont});
        stmt(f->body.get());
        loops_.pop_back();
        a_.bind(cont);
        load_local(it.disp);
        bytes({0x48, 0x83, 0xC0, 0x01});  // add rax, 1
        store_local(it.disp);
        a_.jmp(top);
        a_.bind(end);
        scopes_.pop_back();
    }

    // recognition: khớp mẫu Option/Result theo tag; baseline là nhánh mặc định.
    void recognition_stmt(ast::SwitchStmtNode* sw) {
        scopes_.emplace_back();
        std::string st = expr(sw->condition.get());
        if (!is_opt(st)) fail(sw, "recognition cần uncertainty<T> hoặc causality<T,E>, nhận '" + st + "'");
        bool option = starts_with(st, "uncertainty<");
        auto parts = type_args_of(st);
        slots_ += 2;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long subj = -8L * slots_;
        store_local(subj);
        store_local_rdx(subj + 8);

        int end = a_.new_label();
        std::vector<int> body_labels;
        for (std::size_t i = 0; i < sw->cases.size(); ++i) body_labels.push_back(a_.new_label());
        int default_idx = -1;
        std::vector<int> tags(sw->cases.size(), -1);
        std::vector<std::string> payload(sw->cases.size());
        for (std::size_t i = 0; i < sw->cases.size(); ++i) {
            auto& c = sw->cases[i];
            if (c.is_default) {
                if (default_idx >= 0) fail(sw, "recognition có nhiều nhánh baseline");
                default_idx = static_cast<int>(i);
                continue;
            }
            const std::string& k = c.recog_ctor;
            if (option && k == "void") { tags[i] = 0; }
            else if (option && k == "existent") { tags[i] = 1; payload[i] = parts[0]; }
            else if (!option && k == "fulfilled") { tags[i] = 1; payload[i] = parts[0]; }
            else if (!option && k == "breached") { tags[i] = 2; payload[i] = parts[1]; }
            else fail(sw, "mẫu '" + k + "' không khớp kiểu '" + st + "'");
            bytes({0x48, 0x8B, 0x8D});  // mov rcx, [rbp+tag]
            a_.imm32(static_cast<std::int32_t>(subj + 8));
            bytes({0x48, 0x83, 0xF9, static_cast<std::uint8_t>(tags[i])});  // cmp rcx, tag
            a_.jcc(0x84, body_labels[i]);                                   // je
        }
        a_.jmp(default_idx >= 0 ? body_labels[static_cast<std::size_t>(default_idx)] : end);
        for (std::size_t i = 0; i < sw->cases.size(); ++i) {
            auto& c = sw->cases[i];
            a_.bind(body_labels[i]);
            loops_.push_back({end, -1});
            scopes_.emplace_back();
            if (!c.is_default && !c.recog_bind.empty() && !payload[i].empty()) {
                Local b = new_slot(c.recog_bind, payload[i]);
                bytes({0x48, 0x8B, 0x85});  // mov rax, [rbp+subj]
                a_.imm32(static_cast<std::int32_t>(subj));
                if (payload[i] == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
                store_local(b.disp);
            }
            stmt(c.body.get());
            scopes_.pop_back();
            loops_.pop_back();
            a_.jmp(end);
        }
        a_.bind(end);
        scopes_.pop_back();
    }

    // switch: so sánh tuần tự, không fallthrough; default chỉ chạy khi không case nào khớp.
    // break thoát switch; continue vẫn áp dụng cho vòng lặp bao ngoài.
    void switch_stmt(ast::SwitchStmtNode* sw) {
        if (sw->is_recognition) {
            recognition_stmt(sw);
            return;
        }
        scopes_.emplace_back();
        std::string ct = expr(sw->condition.get());
        if (!is_int(ct)) fail(sw, "switch cần số nguyên, nhận '" + ct + "'");
        Local cond = new_slot("#switch" + std::to_string(hidden_id_++), "origin_integer32");
        store_local(cond.disp);

        int end = a_.new_label();
        std::vector<int> body_labels;
        int default_idx = -1;
        for (std::size_t i = 0; i < sw->cases.size(); ++i) body_labels.push_back(a_.new_label());
        for (std::size_t i = 0; i < sw->cases.size(); ++i) {
            auto& c = sw->cases[i];
            if (c.is_default) {
                if (default_idx >= 0) fail(sw, "switch có nhiều nhánh default");
                default_idx = static_cast<int>(i);
                continue;
            }
            std::string pt = expr(c.pattern.get());
            if (!is_int(pt)) fail(c.pattern.get(), "nhãn case cần số nguyên, nhận '" + pt + "'");
            bytes({0x48, 0x8B, 0x8D});  // mov rcx, [rbp+cond]
            a_.imm32(static_cast<std::int32_t>(cond.disp));
            bytes({0x48, 0x39, 0xC1});  // cmp rcx, rax
            a_.jcc(0x84, body_labels[i]);  // je
        }
        a_.jmp(default_idx >= 0 ? body_labels[static_cast<std::size_t>(default_idx)] : end);
        for (std::size_t i = 0; i < sw->cases.size(); ++i) {
            a_.bind(body_labels[i]);
            loops_.push_back({end, -1});
            stmt(sw->cases[i].body.get());
            loops_.pop_back();
            a_.jmp(end);
        }
        a_.bind(end);
        scopes_.pop_back();
    }

    // Biến cục bộ đã có trong các phạm vi bao quanh của hàm hiện tại (không tính biến toàn cục).
    Local* find_scoped_local(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto f = it->find(name);
            if (f != it->end()) return &f->second;
        }
        return nullptr;
    }

    void declare(ast::Node* n, const std::string& name, const std::string& type_str, ast::Node* init) {
        // Giống VM: establish lại tên đã có trong phạm vi bao quanh thì gán vào biến đó, không che.
        if (find_scoped_local(name)) {
            if (!init) return;
            if (init->kind == ast::NodeKind::ArrayLit) fail(n, "mảng literal chỉ dùng để khởi tạo biến khi biên dịch native");
            std::string it = expr(init);
            Local* outer = find_scoped_local(name);
            if (!outer || outer->bond || outer->cls || is_arr(outer->type) || is_pair(outer->type)) {
                fail(n, "khai báo lại '" + name + "' trong phạm vi con (kiểu này) chưa hỗ trợ khi biên dịch native");
            }
            if (it == "nihility") fail(n, "không thể gán kết quả của hàm không trả về");
            if (!assignable(outer->type, it)) {
                std::string hint = (it == "origin_integer64" && outer->type == "origin_integer32") ? " (giá trị ngoài phạm vi origin_integer32)" : "";
                fail(n, "không gán được kiểu " + it + " cho '" + name + "' kiểu " + outer->type + hint);
            }
            store_var(outer);
            return;
        }
        if (is_arr64(norm_type(type_str))) {
            declare_array64(n, name, init);
            return;
        }
        if (norm_type(type_str) == "array[origin_integer32]") {
            declare_array(n, name, init);
            return;
        }
        if (is_cls(type_str)) {
            declare_cls(n, name, type_str, init);
            return;
        }
        if (init && init->kind == ast::NodeKind::ArrayLit) {
            fail(n, "mảng literal chỉ dùng để khởi tạo biến array[origin_integer32] khi biên dịch native");
        }
        std::string t = type_str;
        // bond T: tham chiếu bắt buộc khởi tạo bằng địa chỉ; lưu như con trỏ nhưng dùng như T.
        bool bond = t.rfind("bond ", 0) == 0;
        if (bond) {
            if (!init) fail(n, "tham chiếu 'bond' phải được khởi tạo bằng địa chỉ");
            t = "spatial_link_core_to " + t.substr(5);
        }
        int sd = init ? stack_depth(init) : -1;
        if (init) {
            if (!t.empty() && norm_type(t) == "origin_integer64") check_i64_lit(init);
            std::string it = expr_to(init, t.empty() ? std::string() : norm_type(t));
            check_u32_lit(init, t.empty() ? it : t);
            if (!t.empty() && norm_type(t) == "origin_integer32" && is_u32(it)) movsxd_eax();  // u32 → i32
            if (it == "nihility") fail(n, "không thể gán kết quả của hàm không trả về");
            if (t.empty()) {
                t = it;
            } else if (!conv_lit(init, norm_type(t), it) && !assignable(norm_type(t), it)) {
                std::string hint = (it == "origin_integer64" && norm_type(t) == "origin_integer32") ? " (giá trị ngoài phạm vi origin_integer32)" : "";
                fail(n, "không gán được kiểu " + it + " cho '" + name + "' kiểu " + t + hint);
            }
        } else {
            mov_rax_imm(0);
            bytes({0x31, 0xD2});  // xor edx, edx (con trỏ không khởi tạo: mô tả = 0)
        }
        t = norm_type(t);
        check_type(n, t);
        long disp;
        if (is_pair(t)) {
            slots_ += 2;
            if (slots_ > max_slots_) max_slots_ = slots_;
            disp = -8L * slots_;
            store_local(disp);
            store_local_rdx(disp + 8);
        } else {
            ++slots_;
            if (slots_ > max_slots_) max_slots_ = slots_;
            disp = -8L * slots_;
            store_local(disp);
        }
        Local l{disp, t};
        l.stack_depth = sd;
        l.bond = bond;
        scopes_.back()[name] = with_depth(l);
    }

    // Biểu thức điều kiện: nhảy tới `false_label` nếu bằng 0.
    void cond_jump_if_false(ast::Node* cond, int false_label) {
        std::string t = expr(cond);
        if (!is_int(t)) fail(cond, "điều kiện phải là số nguyên hoặc judgment, nhận '" + t + "'");
        test_rax();
        a_.jcc(0x84, false_label);  // jz
    }

    void if_stmt(ast::IfStmtNode* s) {
        int end = a_.new_label();
        int next = a_.new_label();
        cond_jump_if_false(s->condition.get(), next);
        stmt(s->then_block.get());
        a_.jmp(end);
        for (auto& branch : s->elif_chain) {
            a_.bind(next);
            next = a_.new_label();
            cond_jump_if_false(branch.first.get(), next);
            stmt(branch.second.get());
            a_.jmp(end);
        }
        a_.bind(next);
        if (s->else_block) stmt(s->else_block.get());
        a_.bind(end);
    }

    // ------------------------------------------------------- biểu thức ----

    // Kết quả ở rax. Trả về kiểu của kết quả.
    // Biểu thức chỉ gồm literal số thực, -x, + - * / (không biến, không lời gọi): khi đích là astral_float32
    // thì tính trực tiếp bằng số học f32 (mỗi literal nạp như f32), thay vì f64 rồi làm tròn.
    bool is_const_flt(ast::Node* n) {
        if (!n) return false;
        if (n->kind == ast::NodeKind::Literal) return static_cast<ast::LiteralNode*>(n)->kind == ast::LiteralKind::Float;
        if (n->kind == ast::NodeKind::UnaryExpr) {
            auto* u = static_cast<ast::UnaryExprNode*>(n);
            return u->op == ast::UnaryOp::Neg && is_const_flt(u->operand.get());
        }
        if (n->kind == ast::NodeKind::BinaryExpr) {
            auto* b = static_cast<ast::BinaryExprNode*>(n);
            bool arith = b->op == ast::BinaryOp::Add || b->op == ast::BinaryOp::Sub ||
                         b->op == ast::BinaryOp::Mul || b->op == ast::BinaryOp::Div;
            return arith && is_const_flt(b->left.get()) && is_const_flt(b->right.get());
        }
        return false;
    }
    // Biểu thức có đích kiểu `target` (rỗng = không biết): chỉ đổi ngữ cảnh khi đích là astral_float32.
    std::string expr_to(ast::Node* n, const std::string& target) {
        if (target == "astral_float32" && is_const_flt(n)) {
            bool save = f32_ctx_;
            f32_ctx_ = true;
            std::string t = expr(n);
            f32_ctx_ = save;
            return t;
        }
        return expr(n);
    }

    std::string expr(ast::Node* n) {
        cur_line_ = n->line;
        switch (n->kind) {
            case ast::NodeKind::Literal: {
                auto* lit = static_cast<ast::LiteralNode*>(n);
                if (lit->kind == ast::LiteralKind::Int) {
                    unsigned long long uv = 0;
                    try {
                        uv = std::stoull(lit->value);
                    } catch (...) {
                        fail(n, "literal '" + lit->value + "' vượt quá dải origin_unsigned64");
                    }
                    mov_rax_imm(static_cast<long long>(uv));  // bit pattern; u64 giữ nguyên 64 bit
                    // Hằng > 2^63-1 chỉ hợp lệ trong ngữ cảnh u64 (xem check_u32_lit/arith).
                    if (uv > 9223372036854775807ULL) return std::string("origin_unsigned64");
                    // Hằng ngoài dải i32 có kiểu i64; gán vào i32 sẽ bị từ chối ở assignable.
                    return uv > 2147483647ULL ? std::string("origin_integer64") : std::string("origin_integer32");
                }
                if (lit->kind == ast::LiteralKind::Bool) {
                    mov_rax_imm(lit->value == "veracious" ? 1 : 0);
                    return "judgment";
                }
                if (lit->kind == ast::LiteralKind::Char) {
                    mov_rax_imm(decode_char_literal(lit->value));
                    return "rune";
                }
                if (lit->kind == ast::LiteralKind::String) {
                    a_.lea_rax_data(a_.data_string(lit->value));
                    bytes({0xBA});  // mov edx, len
                    a_.imm32(static_cast<std::int32_t>(lit->value.size()));
                    return "inscription";
                }
                if (lit->kind == ast::LiteralKind::Float) {
                    if (f32_ctx_) {  // biểu thức toàn literal gán vào astral_float32: nạp như f32 (strtof)
                        emit_f32_lit(n, 0);
                        return std::string("astral_float32");
                    }
                    double d = std::strtod(lit->value.c_str(), nullptr);
                    if (std::isinf(d)) fail(n, "literal '" + lit->value + "' vượt quá dải astral_float64");
                    std::uint64_t bits = 0;
                    std::memcpy(&bits, &d, 8);
                    mov_rax_imm(static_cast<long long>(bits));  // literal mặc định là astral_float64
                    return std::string("astral_float64");
                }
                fail(n, "biểu thức literal này chưa được hỗ trợ khi biên dịch native");
            }
            case ast::NodeKind::FormatString:
                fail(n, "f-string chỉ dùng trực tiếp trong revelation() khi biên dịch native");
            case ast::NodeKind::Identifier: {
                auto* id = static_cast<ast::IdentifierNode*>(n);
                Local* l = find_local(id->name);
                if (!l) fail(n, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
                if (is_arr(l->type)) fail(n, "mảng không dùng được như giá trị khi biên dịch native (chỉ index và cardinality)");
                if (l->cls) fail(n, "biến kiểu lớp không dùng được như giá trị khi biên dịch native (chỉ truy cập trường và method)");
                load_var(l);
                if (l->bond) {  // đọc tham chiếu = đọc giá trị đích
                    check_access();
                    bytes({0x48, 0x63, 0x00});  // movsxd rax, dword [rax]
                    return "origin_integer32";
                }
                return l->type;
            }
            case ast::NodeKind::MemberExpr:
                return field_read(static_cast<ast::MemberExprNode*>(n));
            case ast::NodeKind::BinaryExpr:
                return binary(static_cast<ast::BinaryExprNode*>(n));
            case ast::NodeKind::UnaryExpr: {
                auto* u = static_cast<ast::UnaryExprNode*>(n);
                return unary(n, u->op, u->operand.get());
            }
            case ast::NodeKind::AddressOfExpr:
                return addr_of(n, static_cast<ast::AddressOfExprNode*>(n)->operand.get());
            case ast::NodeKind::DerefExpr:
                return deref(n, static_cast<ast::DerefExprNode*>(n)->operand.get());
            case ast::NodeKind::FuncCall:
                return call(static_cast<ast::FuncCallNode*>(n));
            case ast::NodeKind::IndexExpr: {
                allow64_ = true;
                std::string t = index_addr(n, static_cast<ast::IndexExprNode*>(n));
                if (t == "origin_integer64") bytes({0x48, 0x8B, 0x00});  // mov rax, [rax]
                else bytes({0x48, 0x63, 0x00});  // movsxd rax, dword [rax]
                return t;
            }
            default:
                fail(n, "biểu thức này chưa được hỗ trợ khi biên dịch native");
        }
    }

    std::string unary(ast::Node* n, ast::UnaryOp op, ast::Node* operand) {
        switch (op) {
            case ast::UnaryOp::Neg: {
                // -2147483648: literal 2147483648 chỉ hợp lệ ngay dưới dấu trừ (INT_MIN).
                if (operand->kind == ast::NodeKind::Literal &&
                    static_cast<ast::LiteralNode*>(operand)->kind == ast::LiteralKind::Int &&
                    static_cast<ast::LiteralNode*>(operand)->value == "2147483648") {
                    bytes({0xB8});  // mov eax, INT_MIN
                    a_.imm32(INT32_MIN);
                    movsxd_eax();
                    return "origin_integer32";
                }
                std::string t = expr(operand);
                if (is_flt(t)) {  // lật bit dấu
                    if (t == "astral_float64") bytes({0x48, 0x0F, 0xBA, 0xF8, 0x3F});  // btc rax, 63
                    else bytes({0x0F, 0xBA, 0xF8, 0x1F});                              // btc eax, 31
                    return t;
                }
                if (!is_int(t)) fail(n, "toán tử '-' cần số nguyên");
                bytes({0x48, 0xF7, 0xD8});  // neg rax
                if (t == "origin_integer32") movsxd_eax();
                if (is_u32(t)) { zext_eax(); return t; }
                if (is_u64(t)) return t;
                return t == "origin_integer64" ? std::string("origin_integer64") : std::string("origin_integer32");
            }
            case ast::UnaryOp::Not: {
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '!' cần judgment hoặc số nguyên");
                test_rax();
                bytes({0x0F, 0x94, 0xC0});  // sete al
                bytes({0x0F, 0xB6, 0xC0});  // movzx eax, al
                return "judgment";
            }
            case ast::UnaryOp::BitNot: {
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '~' cần số nguyên");
                bytes({0x48, 0xF7, 0xD0});  // not rax (giữ nguyên dải của kiểu)
                if (is_u32(t)) { zext_eax(); return t; }
                if (is_u64(t)) return t;
                return t == "origin_integer64" ? std::string("origin_integer64") : std::string("origin_integer32");
            }
            case ast::UnaryOp::AddressOf:
                return addr_of(n, operand);
            case ast::UnaryOp::Deref:
                return deref(n, operand);
            default:
                fail(n, "toán tử một ngôi này chưa được hỗ trợ khi biên dịch native");
        }
    }

    std::string addr_of(ast::Node* n, ast::Node* operand) {
        if (operand->kind == ast::NodeKind::IndexExpr) {
            index_addr(n, static_cast<ast::IndexExprNode*>(operand));  // rax = &a[i], đã kiểm tra biên
            return "spatial_link_core_to origin_integer32";
        }
        if (operand->kind != ast::NodeKind::Identifier) fail(n, "'&' chỉ áp dụng cho biến cục bộ hoặc phần tử mảng khi biên dịch native");
        auto* id = static_cast<ast::IdentifierNode*>(operand);
        Local* l = find_local(id->name);
        if (!l) fail(n, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
        if (l->type != "origin_integer32") fail(n, "'&' hiện chỉ hỗ trợ biến origin_integer32 khi biên dịch native");
        if (l->global) {
            if (l->desc < 0) fail(n, "'&' biến toàn cục này chưa có ô mô tả khi biên dịch native");
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(l->disp));   // lea rax, [rip+g]
            a_.rip_bss({0x48, 0x8D, 0x15}, static_cast<std::size_t>(l->desc));   // lea rdx, [rip+desc]
            return "spatial_link_core_to " + l->type;
        }
        // Mô tả {lo = &x, hi = &x + 4} trong 2 ô khung riêng cho lần lấy địa chỉ này.
        slots_ += 2;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long d = -8L * slots_;
        lea_local(l->disp);
        store_local(d);
        bytes({0x48, 0x83, 0xC0, 0x04});  // add rax, 4
        store_local(d + 8);
        lea_local(l->disp);               // rax = &x
        lea_local_rdx(d);                 // rdx = mô tả
        return "spatial_link_core_to " + l->type;
    }

    std::string deref(ast::Node* n, ast::Node* operand) {
        std::string t = expr(operand);
        if (!is_ptr(t) || t != "spatial_link_core_to origin_integer32") fail(n, "'*' cần con trỏ 'spatial_link_core_to origin_integer32', nhận '" + t + "'");
        check_access();
        bytes({0x48, 0x63, 0x00});  // movsxd rax, dword [rax]
        return "origin_integer32";
    }

    std::string binary(ast::BinaryExprNode* b) {
        using Op = ast::BinaryOp;
        Op op = b->op;
        if (op == Op::Assign) return assign(b);
        if (op == Op::AddAssign || op == Op::SubAssign || op == Op::MulAssign || op == Op::DivAssign ||
            op == Op::ModAssign) {
            return compound(b);
        }
        if (op == Op::And || op == Op::Or) return logical(b);

        std::string lt = expr(b->left.get());
        push_val(lt);
        std::string rt = expr(b->right.get());
        if (op == Op::Add && (is_str(lt) || is_str(rt))) {
            if (!is_str(lt) || !is_str(rt)) fail(b, "nối chuỗi chỉ hỗ trợ giữa hai inscription, nhận '" + lt + "' và '" + rt + "'");
            // Vào: rax/rdx = vế phải; ngăn xếp: (len, addr) vế trái. Routine nhận rsi/r8 = trái, rdi/r9 = phải.
            bytes({0x48, 0x89, 0xC7});  // mov rdi, rax (địa chỉ vế phải)
            bytes({0x49, 0x89, 0xD1});  // mov r9, rdx  (độ dài vế phải)
            bytes({0x58});              // pop rax (địa chỉ vế trái)
            bytes({0x41, 0x58});        // pop r8  (độ dài vế trái)
            bytes({0x48, 0x89, 0xC6});  // mov rsi, rax
            a_.call(L_str_concat_);
            return "inscription";
        }
        bytes({0x48, 0x89, 0xC1});  // mov rcx, rax
        bytes({0x58});              // pop rax
        if (is_ptr(lt)) {
            bytes({0x41, 0x58});    // pop r8: mô tả của vế trái
            if (is_ptr(rt) && op == Op::Sub) {
                // p - q chỉ có nghĩa trong cùng một vùng: so sánh mô tả (rdx = mô tả vế phải).
                bytes({0x49, 0x39, 0xD0});  // cmp r8, rdx
                int same = a_.new_label();
                a_.jcc(0x84, same);         // je
                die_with("runtime error: hiệu hai con trỏ thuộc hai vùng bộ nhớ khác nhau");
                a_.bind(same);
            }
            bytes({0x4C, 0x89, 0xC2});      // mov rdx, r8 (mô tả của kết quả ptr±int)
        }
        return arith(b, op, lt, rt);
    }

    // ------------------------------------------------------- số thực ----
    // Literal số thực không có kiểu cố định (mặc định astral_float64). Khi đích là astral_float32,
    // nạp lại đúng bit f32 của chuỗi (strtof, không làm tròn hai lần). Trả về true nếu đã nạp.
    bool f32_ctx_ = false;  // đang tính biểu thức toàn literal cho đích astral_float32 (xem expr_to)

    bool conv_lit(ast::Node* n, const std::string& to, const std::string& from) {
        if (to != "astral_float32" || from != "astral_float64" || !is_float_lit(n)) return false;
        emit_f32_lit(n, 0);
        return true;
    }
    // reg 0 = eax, 1 = ecx: mov reg32, bit f32 của literal.
    void emit_f32_lit(ast::Node* n, int reg) {
        bool neg = false;
        if (n->kind == ast::NodeKind::UnaryExpr) {
            neg = true;
            n = static_cast<ast::UnaryExprNode*>(n)->operand.get();
        }
        auto* lit = static_cast<ast::LiteralNode*>(n);
        float f = std::strtof(lit->value.c_str(), nullptr);
        if (neg) f = -f;
        if (std::isinf(f)) fail(n, "literal '" + lit->value + "' vượt quá dải astral_float32");
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, 4);
        bytes({static_cast<std::uint8_t>(reg == 0 ? 0xB8 : 0xB9)});  // mov eax/ecx, imm32
        a_.imm32(static_cast<std::int32_t>(bits));
    }
    // rax = vế trái, rcx = vế phải (bit pattern). Số học: + - * /. So sánh cho kết quả judgment.
    // Hai vế phải cùng kiểu; literal bên còn lại nhận kiểu của vế kia. So sánh với NaN luôn sai, trừ !=.
    std::string float_arith(ast::Node* n, ast::BinaryOp op, const std::string& lt_in, const std::string& rt_in) {
        using Op = ast::BinaryOp;
        std::string lt = lt_in, rt = rt_in;
        auto* bn = (n && n->kind == ast::NodeKind::BinaryExpr) ? static_cast<ast::BinaryExprNode*>(n) : nullptr;
        if (lt != rt) {
            if (bn && lt == "astral_float64" && rt == "astral_float32" && is_float_lit(bn->left.get())) {
                emit_f32_lit(bn->left.get(), 0);
                lt = rt;
            } else if (bn && lt == "astral_float32" && rt == "astral_float64" && is_float_lit(bn->right.get())) {
                emit_f32_lit(bn->right.get(), 1);
                rt = lt;
            } else {
                fail(n, "toán hạng số thực phải cùng kiểu, nhận '" + lt + "' và '" + rt + "'");
            }
        }
        const bool f32 = lt == "astral_float32";
        // xmm0 = rax, xmm1 = rcx
        if (f32) bytes({0x66, 0x0F, 0x6E, 0xC0, 0x66, 0x0F, 0x6E, 0xC9});                  // movd xmm0, eax; movd xmm1, ecx
        else bytes({0x66, 0x48, 0x0F, 0x6E, 0xC0, 0x66, 0x48, 0x0F, 0x6E, 0xC9});          // movq xmm0, rax; movq xmm1, rcx
        // ucomi: swap = so sánh xmm1 với xmm0, để Lt/Le dùng seta/setae cùng chiều với Gt/Ge.
        auto ucomi = [&](bool swap) {
            std::uint8_t modrm = swap ? 0xC8 : 0xC1;
            if (f32) bytes({0x0F, 0x2E, modrm});
            else bytes({0x66, 0x0F, 0x2E, modrm});
        };
        switch (op) {
            case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: {
                std::uint8_t opc = op == Op::Add ? 0x58 : op == Op::Sub ? 0x5C : op == Op::Mul ? 0x59 : 0x5E;
                if (f32) bytes({0xF3, 0x0F, opc, 0xC1});  // addss/subss/mulss/divss xmm0, xmm1
                else bytes({0xF2, 0x0F, opc, 0xC1});      // addsd/subsd/mulsd/divsd xmm0, xmm1
                if (f32) bytes({0x66, 0x0F, 0x7E, 0xC0});    // movd eax, xmm0
                else bytes({0x66, 0x48, 0x0F, 0x7E, 0xC0});  // movq rax, xmm0
                return lt;
            }
            case Op::Lt: case Op::Le:
                ucomi(true);
                bytes({0x0F, static_cast<std::uint8_t>(op == Op::Lt ? 0x97 : 0x93), 0xC0});  // seta/setae al
                break;
            case Op::Gt: case Op::Ge:
                ucomi(false);
                bytes({0x0F, static_cast<std::uint8_t>(op == Op::Gt ? 0x97 : 0x93), 0xC0});
                break;
            case Op::Eq:
                ucomi(false);
                bytes({0x0F, 0x94, 0xC0});  // sete al
                bytes({0x0F, 0x9B, 0xC1});  // setnp cl (NaN: ZF=1 nhưng PF=1)
                bytes({0x20, 0xC8});        // and al, cl
                break;
            case Op::Ne:
                ucomi(false);
                bytes({0x0F, 0x95, 0xC0});  // setne al
                bytes({0x0F, 0x9A, 0xC1});  // setp cl
                bytes({0x08, 0xC8});        // or al, cl
                break;
            default:
                fail(n, "toán tử này chưa hỗ trợ cho số thực khi biên dịch native (chỉ + - * / và so sánh)");
        }
        bytes({0x0F, 0xB6, 0xC0});  // movzx eax, al
        return "judgment";
    }

    // rax = lhs, rcx = rhs. Kết quả vào rax.
    std::string arith(ast::Node* n, ast::BinaryOp op, const std::string& lt_in, const std::string& rt_in) {
        using Op = ast::BinaryOp;
        if (is_flt(lt_in) || is_flt(rt_in)) return float_arith(n, op, lt_in, rt_in);
        std::string lt = lt_in, rt = rt_in;
        // Literal (kiểu i64 vì lớn hơn i32) đặt cạnh biến u32 thì nhận kiểu u32, như VM.
        if (n && n->kind == ast::NodeKind::BinaryExpr) {
            auto* bn = static_cast<ast::BinaryExprNode*>(n);
            // Literal lớn (i64 hoặc u64) đặt cạnh biến không dấu thì nhận kiểu của biến đó, như VM.
            if ((lt == "origin_integer64" || is_u64(lt)) && is_uns(rt) && is_int_lit(bn->left.get())) {
                std::string target = is_u64(rt) ? std::string("origin_unsigned64") : std::string("origin_unsigned32");
                check_u32_lit(bn->left.get(), target);
                lt = target;
            }
            if ((rt == "origin_integer64" || is_u64(rt)) && is_uns(lt) && is_int_lit(bn->right.get())) {
                std::string target = is_u64(lt) ? std::string("origin_unsigned64") : std::string("origin_unsigned32");
                check_u32_lit(bn->right.get(), target);
                rt = target;
            }
        }
        // Kết quả i32 được cắt về 32 bit (sign-extend); u32 cắt về 32 bit không dấu; i64 giữ nguyên.
        std::string w = wide(lt, rt);
        const bool u32 = is_u32(w);
        const bool u64 = is_u64(w);
        const bool uns = u32 || u64;
        auto narrow_if_i32 = [&]() {
            if (w == "origin_integer32") movsxd_eax();
            else if (u32) zext_eax();
        };
        switch (op) {
            case Op::Add:
                if (is_ptr(lt) && is_int(rt)) {
                    scale4(0);  // rcx *= 4
                    bytes({0x48, 0x01, 0xC8});  // add rax, rcx
                    return lt;
                }
                if (is_int(lt) && is_ptr(rt)) {
                    scale4(1);  // rax *= 4
                    bytes({0x48, 0x01, 0xC8});
                    return rt;
                }
                require_ints(n, lt, rt, "+");
                bytes({0x48, 0x01, 0xC8});  // add rax, rcx
                narrow_if_i32();
                return w;
            case Op::Sub:
                if (is_ptr(lt) && is_ptr(rt)) {
                    bytes({0x48, 0x29, 0xC8});        // sub rax, rcx (byte)
                    bytes({0x48, 0xC1, 0xF8, 0x02});  // sar rax, 2 (số phần tử i32)
                    return "origin_integer32";
                }
                if (is_ptr(lt) && is_int(rt)) {
                    scale4(0);
                    bytes({0x48, 0x29, 0xC8});  // sub rax, rcx
                    return lt;
                }
                require_ints(n, lt, rt, "-");
                bytes({0x48, 0x29, 0xC8});  // sub rax, rcx
                narrow_if_i32();
                return w;
            case Op::Mul:
                require_ints(n, lt, rt, "*");
                bytes({0x48, 0x0F, 0xAF, 0xC1});  // imul rax, rcx
                narrow_if_i32();
                return w;
            case Op::Div:
            case Op::Mod:
                require_ints(n, lt, rt, op == Op::Div ? "/" : "%");
                if (u64) {
                    div_u64_sequence(op == Op::Mod);
                    return w;
                }
                if (u32) {
                    div_u32_sequence(op == Op::Mod);
                    return w;
                }
                div_sequence(op == Op::Mod, w == "origin_integer64");
                return w;
            case Op::Lt: case Op::Gt: case Op::Le: case Op::Ge: case Op::Eq: case Op::Ne: {
                bool ok = (is_scalar(lt) && is_scalar(rt)) || (is_ptr(lt) && lt == rt);
                if (!ok) fail(n, "so sánh giữa '" + lt + "' và '" + rt + "' không hợp lệ");
                if (u32) { zext_eax(); zext_ecx(); }  // so sánh u32 trên 32 bit (u64 dùng nguyên 64 bit)
                bytes({0x48, 0x39, 0xC8});  // cmp rax, rcx
                std::uint8_t cc = uns
                    ? (op == Op::Lt ? CC_B : op == Op::Gt ? CC_A : op == Op::Le ? CC_BE
                       : op == Op::Ge ? CC_AE : op == Op::Eq ? CC_E : CC_NE)
                    : (op == Op::Lt ? CC_L : op == Op::Gt ? CC_G : op == Op::Le ? CC_LE
                       : op == Op::Ge ? CC_GE : op == Op::Eq ? CC_E : CC_NE);
                bytes({0x0F, static_cast<std::uint8_t>(0x90 | cc), 0xC0});  // setcc al
                bytes({0x0F, 0xB6, 0xC0});                                    // movzx eax, al
                return "judgment";
            }
            case Op::BitAnd:
                require_ints(n, lt, rt, "&");
                bytes({0x48, 0x21, 0xC8});  // and rax, rcx (không làm lệch dải i32)
                if (u32) zext_eax();
                return w;
            case Op::BitOr:
                require_ints(n, lt, rt, "|");
                bytes({0x48, 0x09, 0xC8});  // or rax, rcx
                if (u32) zext_eax();
                return w;
            case Op::BitXor:
                require_ints(n, lt, rt, "^");
                bytes({0x48, 0x31, 0xC8});  // xor rax, rcx
                if (u32) zext_eax();
                return w;
            case Op::Shl:
                require_ints(n, lt, rt, "<<");
                if (u32) bytes({0x83, 0xE1, 0x1F});  // and ecx, 31 (như VM cho u32)
                else if (u64) bytes({0x83, 0xE1, 0x3F});  // and ecx, 63 (u64)
                bytes({0x48, 0xD3, 0xE0});  // shl rax, cl
                narrow_if_i32();
                return w;
            case Op::Shr:
                require_ints(n, lt, rt, ">>");
                if (uns) {
                    if (u32) zext_eax();
                    bytes({0x83, 0xE1, static_cast<std::uint8_t>(u64 ? 0x3F : 0x1F)});  // and ecx, 63|31
                    bytes({0x48, 0xD3, 0xE8});  // shr rax, cl (logic, không dấu)
                    return w;
                }
                bytes({0x48, 0xD3, 0xF8});  // sar rax, cl
                return w;
            default:
                fail(n, "toán tử này chưa được hỗ trợ khi biên dịch native");
        }
    }

    void require_ints(ast::Node* n, const std::string& lt, const std::string& rt, const char* op) {
        if (!is_scalar(lt) || !is_scalar(rt)) {
            fail(n, std::string("toán tử '") + op + "' cần số nguyên, nhận '" + lt + "' và '" + rt + "'");
        }
    }

    // which = 0: nhân rcx với 4. which = 1: nhân rax với 4 (đổi đơn vị con trỏ sang byte).
    void scale4(int which) {
        if (which == 0) {
            bytes({0x48, 0x6B, 0xC9, 0x04});  // imul rcx, rcx, 4
        } else {
            bytes({0x48, 0x6B, 0xC0, 0x04});  // imul rax, rax, 4
        }
    }

    // rax = lhs, rcx = rhs (đã sign-extend). Dùng idiv 64 bit: với i32 vẫn đúng vì
    // INT_MIN / -1 ra 2^31 rồi được cắt về INT_MIN bởi movsxd (wrap như trước).
    void div_sequence(bool mod, bool wide_result) {
        bytes({0x48, 0x85, 0xC9});  // test rcx, rcx
        int ok = a_.new_label();
        a_.jcc(0x85, ok);           // jnz
        die_with("runtime error: division by zero");
        a_.bind(ok);
        bytes({0x48, 0x83, 0xF9, 0xFF});  // cmp rcx, -1 (tránh #DE khi MIN / -1)
        int normal = a_.new_label();
        int done = a_.new_label();
        a_.jcc(0x85, normal);             // jne
        if (mod) {
            bytes({0x31, 0xC0});          // xor eax, eax
        } else {
            bytes({0x48, 0xF7, 0xD8});    // neg rax
        }
        a_.jmp(done);
        a_.bind(normal);
        bytes({0x48, 0x99});              // cqo
        bytes({0x48, 0xF7, 0xF9});        // idiv rcx
        if (mod) bytes({0x48, 0x89, 0xD0});  // mov rax, rdx
        a_.bind(done);
        if (!wide_result) movsxd_eax();
    }

    // Chia/lấy dư không dấu 32 bit: rax, rcx được zero-extend trước khi div.
    void div_u32_sequence(bool mod) {
        zext_eax();
        zext_ecx();
        div_u64_sequence(mod);
    }
    // Chia/lấy dư không dấu 64 bit (rax, rcx giữ nguyên 64 bit).
    void div_u64_sequence(bool mod) {
        bytes({0x48, 0x85, 0xC9});  // test rcx, rcx
        int ok = a_.new_label();
        a_.jcc(0x85, ok);           // jnz
        die_with("runtime error: division by zero");
        a_.bind(ok);
        bytes({0x31, 0xD2});        // xor edx, edx
        bytes({0x48, 0xF7, 0xF1});  // div rcx
        if (mod) bytes({0x48, 0x89, 0xD0});  // mov rax, rdx
    }

    std::string assign(ast::BinaryExprNode* b) {
        ast::Node* lhs = b->left.get();
        if (lhs->kind == ast::NodeKind::MemberExpr) return field_write(b, static_cast<ast::MemberExprNode*>(lhs));
        if (lhs->kind == ast::NodeKind::Identifier) {
            auto* id = static_cast<ast::IdentifierNode*>(lhs);
            Local* l = find_local(id->name);
            if (!l) fail(b, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
            if (l->bond) {  // gán vào tham chiếu = ghi qua con trỏ
                if (l->global) fail(b, "tham chiếu 'bond' toàn cục chưa hỗ trợ khi biên dịch native");
                std::string brt = expr(b->right.get());
                if (!is_int(brt)) fail(b, "chỉ ghi được giá trị origin_integer32 qua tham chiếu 'bond', nhận '" + brt + "'");
                bytes({0x50});              // push rax (giá trị)
                load_var(l);                // rax = địa chỉ đích
                check_access();
                bytes({0x59});              // pop rcx
                bytes({0x89, 0x08});        // mov [rax], ecx
                bytes({0x48, 0x89, 0xC8});  // mov rax, rcx
                return "origin_integer32";
            }
            std::string lt = l->type;
            if (is_arr(lt)) fail(b, "gán toàn bộ mảng chưa hỗ trợ khi biên dịch native");
            if (l->global && is_ptr(lt) && !global_ptr_src_ok(b->right.get())) {
                fail(b, "con trỏ toàn cục khi biên dịch native chỉ nhận địa chỉ phần tử của mảng toàn cục "
                        "hoặc con trỏ toàn cục khác (không sở hữu bộ nhớ)");
            }
            int rhs_depth = stack_depth(b->right.get());
            std::string rt = expr_to(b->right.get(), lt);
            check_u32_lit(b->right.get(), lt);
            if (lt == "origin_integer32" && is_u32(rt)) movsxd_eax();  // u32 → i32
            if (!conv_lit(b->right.get(), lt, rt) && !assignable(lt, rt)) {
                std::string hint = (rt == "origin_integer64" && lt == "origin_integer32") ? " (giá trị ngoài phạm vi origin_integer32)" : "";
                fail(b, "không gán được kiểu " + rt + " cho '" + id->name + "' kiểu " + lt + hint);
            }
            if (rhs_depth >= 0) {
                // Con trỏ tới bộ nhớ của phạm vi trong không được sống lâu hơn bộ nhớ đó.
                if (rhs_depth > l->depth) {
                    fail(b, "con trỏ tới biến hoặc mảng của phạm vi trong không được gán ra biến '" + id->name + "' ở phạm vi ngoài");
                }
                l->stack_depth = std::max(l->stack_depth, rhs_depth);
            }
            store_var(l);
            return lt;
        }
        if (lhs->kind == ast::NodeKind::IndexExpr) {
            auto* ix = static_cast<ast::IndexExprNode*>(lhs);
            if (ix->object->kind != ast::NodeKind::Identifier) fail(b, "chỉ index được mảng cục bộ khi biên dịch native");
            Local* al = find_local(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
            if (!al || !is_arr(al->type)) fail(b, "chỉ index được mảng array[origin_integer32] hoặc array[origin_integer64] khi biên dịch native");
            const std::string et = arr_elem(al->type);
            std::string rt = expr(b->right.get());
            if (!assignable(et, rt)) fail(b, "phần tử mảng cần " + et + ", nhận '" + rt + "'");
            bytes({0x50});                     // push rax (giá trị)
            allow64_ = true;
            index_addr(b, ix);                 // rax = &a[i]
            bytes({0x59});                     // pop rcx
            if (et == "origin_integer64") bytes({0x48, 0x89, 0x08});  // mov [rax], rcx
            else bytes({0x89, 0x08});          // mov [rax], ecx
            bytes({0x48, 0x89, 0xC8});         // mov rax, rcx
            return et;
        }
        ast::Node* target = nullptr;
        if (lhs->kind == ast::NodeKind::DerefExpr) {
            target = static_cast<ast::DerefExprNode*>(lhs)->operand.get();
        } else if (lhs->kind == ast::NodeKind::UnaryExpr &&
                   static_cast<ast::UnaryExprNode*>(lhs)->op == ast::UnaryOp::Deref) {
            target = static_cast<ast::UnaryExprNode*>(lhs)->operand.get();
        }
        if (!target) fail(b, "vế trái phải là biến hoặc *con_trỏ");
        std::string rt = expr(b->right.get());
        if (!is_int(rt)) fail(b, "chỉ ghi được giá trị origin_integer32/judgment qua con trỏ, nhận '" + rt + "'");
        bytes({0x50});                       // push rax (giá trị)
        std::string pt = expr(target);
        if (pt != "spatial_link_core_to origin_integer32") fail(b, "'*' cần con trỏ 'spatial_link_core_to origin_integer32', nhận '" + pt + "'");
        check_access();
        bytes({0x59});                       // pop rcx (giá trị)
        bytes({0x89, 0x08});                 // mov [rax], ecx
        bytes({0x48, 0x89, 0xC8});           // mov rax, rcx
        return "origin_integer32";
    }

    std::string compound(ast::BinaryExprNode* b) {
        using Op = ast::BinaryOp;
        if (b->left->kind == ast::NodeKind::IndexExpr) {
            // a[i] op= v: địa chỉ phần tử cất trên stack (div làm hỏng rdx nên không giữ ở đó).
            Op base = b->op == Op::AddAssign ? Op::Add : b->op == Op::SubAssign ? Op::Sub
                    : b->op == Op::MulAssign ? Op::Mul : b->op == Op::DivAssign ? Op::Div : Op::Mod;
            index_addr(b, static_cast<ast::IndexExprNode*>(b->left.get()));  // rax = &a[i]
            bytes({0x50});                                  // push addr
            bytes({0x48, 0x63, 0x00});                      // movsxd rax, dword [rax]: giá trị cũ
            bytes({0x50});                                  // push old
            std::string rt = expr(b->right.get());
            bytes({0x48, 0x89, 0xC1});                      // mov rcx, rax
            bytes({0x58});                                  // pop rax (old)
            std::string res = arith(b, base, "origin_integer32", rt);
            if (!assignable("origin_integer32", res)) fail(b, "kết quả '" + res + "' không gán được cho phần tử mảng origin_integer32");
            bytes({0x5A});                                  // pop rdx (addr)
            bytes({0x89, 0x02});                            // mov [rdx], eax
            return "origin_integer32";
        }
        ast::Node* deref_target = nullptr;
        if (b->left->kind == ast::NodeKind::DerefExpr) {
            deref_target = static_cast<ast::DerefExprNode*>(b->left.get())->operand.get();
        } else if (b->left->kind == ast::NodeKind::UnaryExpr &&
                   static_cast<ast::UnaryExprNode*>(b->left.get())->op == ast::UnaryOp::Deref) {
            deref_target = static_cast<ast::UnaryExprNode*>(b->left.get())->operand.get();
        }
        if (deref_target) {
            // *p op= v: địa chỉ đọc từ p, cất trên stack như a[i] op= v.
            Op base = b->op == Op::AddAssign ? Op::Add : b->op == Op::SubAssign ? Op::Sub
                    : b->op == Op::MulAssign ? Op::Mul : b->op == Op::DivAssign ? Op::Div : Op::Mod;
            std::string pt = expr(deref_target);
            if (pt != "spatial_link_core_to origin_integer32") fail(b, "'*' cần con trỏ 'spatial_link_core_to origin_integer32', nhận '" + pt + "'");
            check_access();
            bytes({0x50});                                  // push addr
            bytes({0x48, 0x63, 0x00});                      // movsxd rax, dword [rax]: giá trị cũ
            bytes({0x50});                                  // push old
            std::string rt = expr(b->right.get());
            bytes({0x48, 0x89, 0xC1});                      // mov rcx, rax
            bytes({0x58});                                  // pop rax (old)
            std::string res = arith(b, base, "origin_integer32", rt);
            if (!assignable("origin_integer32", res)) fail(b, "kết quả '" + res + "' không gán được cho '*con_trỏ' origin_integer32");
            bytes({0x5A});                                  // pop rdx (addr)
            bytes({0x89, 0x02});                            // mov [rdx], eax
            return "origin_integer32";
        }
        if (b->left->kind != ast::NodeKind::Identifier) fail(b, "toán tử gán ghép chỉ áp dụng cho biến hoặc phần tử mảng");
        auto* id = static_cast<ast::IdentifierNode*>(b->left.get());
        Local* l = find_local(id->name);
        if (!l) fail(b, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
        Op base = b->op == Op::AddAssign ? Op::Add : b->op == Op::SubAssign ? Op::Sub
                : b->op == Op::MulAssign ? Op::Mul : b->op == Op::DivAssign ? Op::Div : Op::Mod;
        std::string lt = l->type;
        if (is_arr(lt)) fail(b, "gán ghép trên mảng chưa hỗ trợ khi biên dịch native");
        load_var(l);
        push_val(lt);
        std::string rt = expr(b->right.get());
        bytes({0x48, 0x89, 0xC1});  // mov rcx, rax
        bytes({0x58});              // pop rax
        if (is_pair(lt)) bytes({0x5A});  // pop rdx
        std::string res = arith(b, base, lt, rt);
        if (!assignable(lt, res)) fail(b, "kết quả '" + res + "' không gán được cho '" + id->name + "'");
        store_var(l);
        return lt;
    }

    std::string logical(ast::BinaryExprNode* b) {
        bool is_and = b->op == ast::BinaryOp::And;
        int short_label = a_.new_label();
        int end = a_.new_label();
        std::string lt = expr(b->left.get());
        if (!is_int(lt)) fail(b, "toán tử logic cần judgment");
        test_rax();
        a_.jcc(is_and ? 0x84 : 0x85, short_label);  // and: jz; or: jnz
        std::string rt = expr(b->right.get());
        if (!is_int(rt)) fail(b, "toán tử logic cần judgment");
        test_rax();
        bytes({0x0F, 0x95, 0xC0});  // setne al
        bytes({0x0F, 0xB6, 0xC0});  // movzx eax, al
        a_.jmp(end);
        a_.bind(short_label);
        mov_rax_imm(is_and ? 0 : 1);
        a_.bind(end);
        return "judgment";
    }

    // Gọi hàm / builtin. Kết quả ở rax.
    std::string call(ast::FuncCallNode* c) {
        cur_line_ = c->line;
        if (c->name == "revelation" || (c->name == "akashic_record" && c->qualified_name.empty())) {
            // akashic_record: in như revelation nhưng không xuống dòng (VM: không in '\n').
            for (std::size_t i = 0; i < c->args.size(); ++i) {
                if (i > 0) write_text(" ");
                ast::Node* arg = c->args[i].get();
                if (arg->kind == ast::NodeKind::Literal &&
                    static_cast<ast::LiteralNode*>(arg)->kind == ast::LiteralKind::String) {
                    write_text(static_cast<ast::LiteralNode*>(arg)->value);
                } else {
                    print_value(arg);
                }
            }
            if (c->name == "revelation") write_text("\n");
            bytes({0x31, 0xC0});
            return "nihility";
        }
        if (c->name == "cataclysm_of_fatality" && c->qualified_name.empty()) {
            // panic: ghi "panic: <msg>\n" ra stderr rồi thoát mã 1 (VM: "panic: <msg>").
            if (c->args.size() != 1) fail(c, "cataclysm_of_fatality cần đúng 1 đối số chuỗi");
            std::string t = expr(c->args[0].get());  // rax = địa chỉ, rdx = độ dài
            if (!is_str(t)) fail(c, "cataclysm_of_fatality cần đối số kiểu inscription");
            bytes({0x52});  // push rdx (độ dài)
            bytes({0x50});  // push rax (địa chỉ)
            a_.lea_rsi_data(a_.data_string("panic: "));
            bytes({0xBA}); a_.imm32(7);                         // mov edx, 7
            bytes({0xBF}); a_.imm32(2);                         // mov edi, 2 (stderr)
            sys_nr(Sys::Write);
            sys_insn(Sys::Write);
            bytes({0x5E});  // pop rsi (địa chỉ chuỗi)
            bytes({0x5A});  // pop rdx (độ dài)
            bytes({0xBF}); a_.imm32(2);
            sys_nr(Sys::Write);
            sys_insn(Sys::Write);
            a_.lea_rsi_data(a_.data_string("\n"));
            bytes({0xBA}); a_.imm32(1);
            bytes({0xBF}); a_.imm32(2);
            sys_nr(Sys::Write);
            sys_insn(Sys::Write);
            emit_exit_flush();
            sys_nr(Sys::Exit);
            bytes({0xBF}); a_.imm32(1);
            sys_insn(Sys::Exit);
            return "nihility";
        }
        if (c->name == "rune_fusion" && c->qualified_name.empty()) {
            // f-string: nối các phần theo thứ tự. Phần số được đổi sang chuỗi thập phân.
            bytes({0x31, 0xC0});  // xor eax, eax (chuỗi rỗng: địa chỉ 0, độ dài 0)
            bytes({0x50});        // push rax (độ dài)
            bytes({0x50});        // push rax (địa chỉ)
            for (auto& arg : c->args) {
                std::string t = expr(arg.get());
                if (is_int(t)) {
                    if (t == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
                    a_.call(L_int_to_str_);
                } else if (!is_str(t)) {
                    fail(arg.get(), "f-string không hỗ trợ phần kiểu '" + t + "' khi biên dịch native");
                }
                bytes({0x48, 0x89, 0xC7});  // mov rdi, rax (địa chỉ phần)
                bytes({0x49, 0x89, 0xD1});  // mov r9, rdx  (độ dài phần)
                bytes({0x5E});              // pop rsi (địa chỉ kết quả đang dựng)
                bytes({0x41, 0x58});        // pop r8  (độ dài kết quả đang dựng)
                a_.call(L_str_concat_);
                bytes({0x52});              // push rdx
                bytes({0x50});              // push rax
            }
            bytes({0x58});  // pop rax (địa chỉ)
            bytes({0x5A});  // pop rdx (độ dài)
            return "inscription";
        }
        if ((c->name == "to_float64" || c->name == "to_float32" || c->name == "to_integer32" ||
             c->name == "to_integer64") && c->qualified_name.empty()) {
            return conv_builtin(c);
        }
        if (c->name == "cardinality" && c->qualified_name.empty()) {
            if (c->args.size() == 1 && c->args[0]->kind == ast::NodeKind::FuncCall) {
                eval_array_call(c->args[0].get());
                bytes({0x48, 0x89, 0xD0});  // mov rax, rdx (độ dài)
                return "origin_integer32";
            }
            if (c->args.size() != 1 || c->args[0]->kind != ast::NodeKind::Identifier) {
                fail(c, "cardinality khi biên dịch native chỉ nhận tên một mảng array[origin_integer32] cục bộ hoặc lời gọi hàm trả về mảng");
            }
            Local* l = find_local(static_cast<ast::IdentifierNode*>(c->args[0].get())->name);
            if (!l || !is_arr(l->type)) fail(c, "cardinality khi biên dịch native chỉ nhận mảng array[origin_integer32]");
            if (l->dyn) {
                bytes({0x48, 0x8B, 0x85});               // mov rax, [rbp+len]
                a_.imm32(static_cast<std::int32_t>(l->len_disp));
            } else {
                mov_rax_imm(l->len);
            }
            return "origin_integer32";
        }
        std::string opt_result;
        if (option_builtin(c, opt_result)) return opt_result;
        if (heap_builtin(c, opt_result)) return opt_result;
        if (io_intrinsic(c, opt_result)) return opt_result;
        if (string_intrinsic(c, opt_result)) return opt_result;
        if (c->name == "bare_genesis") {
            if (c->args.size() != 1) fail(c, "bare_genesis cần đúng 1 đối số");
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "bare_genesis cần số nguyên");
            a_.call(L_raw_alloc_);
            return "spatial_link_core_to origin_integer32";
        }
        if (c->name == "primordial_release") {
            if (c->args.size() != 1) fail(c, "primordial_release cần đúng 1 đối số");
            const ast::Node* a0 = c->args[0].get();
            if (a0->kind == ast::NodeKind::Literal && static_cast<const ast::LiteralNode*>(a0)->kind == ast::LiteralKind::Int &&
                static_cast<const ast::LiteralNode*>(a0)->value == "0") {
                return "nihility";  // free(0): không làm gì
            }
            std::string t = expr(c->args[0].get());
            if (!is_ptr(t)) fail(c, "primordial_release cần con trỏ");
            a_.call(L_raw_free_);
            return "nihility";
        }
        // Gọi mod::fn có receiver là tên module; method (receiver khác) chưa hỗ trợ native.
        if (c->receiver && c->qualified_name.empty()) return method_call(c);
        PendingDst pd = pending_dst_;  // đích chờ của lời gọi này (không lan sang lời gọi lồng trong đối số)
        pending_dst_ = PendingDst{};
        const std::string callee = c->qualified_name.empty() ? c->name : c->qualified_name;
        if (externs_.count(callee)) return extern_call(c, callee);
        auto it = funcs_.find(callee);
        if (it == funcs_.end()) fail(c, "hàm '" + callee + "' chưa được hỗ trợ khi biên dịch native");
        const Func& f = it->second;
        if (c->args.size() != f.params.size()) {
            fail(c, "hàm '" + callee + "' cần " + std::to_string(f.params.size()) + " đối số, nhận " +
                        std::to_string(c->args.size()));
        }
        std::size_t slots = 0;
        for (auto& p : f.params) {
            std::string pn = norm_type(p.second);
            slots += (is_arr(pn) || is_pair(pn)) ? 2 : 1;
        }
        for (std::size_t i = 0; i < c->args.size(); ++i) {
            std::string pt = norm_type(f.params[i].second);
            if (is_cls(pt)) {
                push_struct_arg(c, i, pt);
                continue;
            }
            if (is_arr(pt)) {
                push_array_arg(c, i);
                continue;
            }
            check_u32_lit(c->args[i].get(), pt);
            std::string t = expr_to(c->args[i].get(), pt);
            if (!conv_lit(c->args[i].get(), pt, t) && !assignable(pt, t)) fail(c, "đối số " + std::to_string(i + 1) + " của '" + callee + "' cần '" + pt + "', nhận '" + t + "'");
            push_val(t);
        }
        if (norm_type(f.ret) == "array[origin_integer32]" && array_ret_len(callee, c) > 0) {
            if (!pd.set) {
                fail(c, "lời gọi hàm trả về mảng cục bộ chỉ dùng được trong khai báo: establish origin_integer32[] x = " + callee + "(...);");
            }
            if (pd.slot) load_local(pd.disp);                                           // rax = đích (ô khung)
            else { bytes({0x48, 0x8D, 0x85}); a_.imm32(static_cast<std::int32_t>(pd.disp)); }  // lea rax, [rbp+disp]
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(ret_dst_bss()));    // mov [rip+ret_dst], rax
        }
        a_.call(f.label);
        if (slots > 0) {
            bytes({0x48, 0x81, 0xC4});  // add rsp, 8*slots
            a_.imm32(static_cast<std::int32_t>(8 * slots));
        }
        return f.ret;
    }

    // Hàm dựng sẵn Option/Result. Trả true nếu c là một trong các hàm đó (kết quả: kiểu trong out).
    bool option_builtin(ast::FuncCallNode* c, std::string& out) {
        const std::string& nm = c->name;
        static const std::set<std::string> names = {
            "void", "existent", "fulfilled", "breached", "has_essence", "is_void", "is_sanctioned",
            "is_breached", "unseal", "fallback_extract", "unseal_virtue", "unseal_error"};
        if (!c->qualified_name.empty() || !names.count(nm)) return false;
        auto need = [&](std::size_t k) {
            if (c->args.size() != k) fail(c, "'" + nm + "' cần " + std::to_string(k) + " đối số, nhận " + std::to_string(c->args.size()));
        };
        // Kiểm tra họ kiểu của đối số Option/Result; trả về các tham số kiểu.
        auto family = [&](ast::Node* arg, const char* head) {
            std::string t = expr(arg);
            if (!starts_with(t, (std::string(head) + "<").c_str())) fail(arg, "'" + nm + "' cần " + head + "<...>, nhận '" + t + "'");
            return t;
        };
        auto movsxd_if_i32 = [&](const std::string& t) {
            if (t == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
        };
        // Payload trong rax là 64-bit; i32 được mở rộng dấu để so sánh/số học đúng.
        if (nm == "void") {
            need(0);
            bytes({0x31, 0xC0});  // xor eax, eax
            bytes({0x31, 0xD2});  // xor edx, edx (tag 0 = void)
            out = "uncertainty<?>";
            return true;
        }
        if (nm == "existent" || nm == "fulfilled" || nm == "breached") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "'" + nm + "' cần số nguyên, nhận '" + t + "'");
            movsxd_if_i32(t);
            bytes({0xBA});  // mov edx, tag
            a_.imm32(nm == "breached" ? 2 : 1);
            if (nm == "existent") out = "uncertainty<" + t + ">";
            else if (nm == "fulfilled") out = "causality<" + t + ",?>";
            else out = "causality<?," + t + ">";
            return true;
        }
        if (nm == "has_essence" || nm == "is_void" || nm == "is_sanctioned" || nm == "is_breached") {
            need(1);
            bool option = nm == "has_essence" || nm == "is_void";
            family(c->args[0].get(), option ? "uncertainty" : "causality");
            int want = (nm == "has_essence" || nm == "is_sanctioned") ? 1 : (nm == "is_void" ? 0 : 2);
            bytes({0x31, 0xC9});              // xor ecx, ecx
            bytes({0x48, 0x83, 0xFA});        // cmp rdx, imm8
            bytes({static_cast<std::uint8_t>(want)});
            bytes({0x0F, 0x94, 0xC1});        // sete cl
            bytes({0x48, 0x89, 0xC8});        // mov rax, rcx
            out = "judgment";
            return true;
        }
        if (nm == "unseal" || nm == "fallback_extract") {
            need(nm == "unseal" ? 1 : 2);
            std::string t = family(c->args[0].get(), "uncertainty");
            std::string inner = type_args_of(t)[0];
            if (!is_int(inner)) fail(c, "'" + nm + "' cần Option có kiểu nguyên xác định, nhận '" + t + "'");
            if (nm == "unseal") {
                bytes({0x48, 0x83, 0xFA, 0x01});  // cmp rdx, 1
                int ok = a_.new_label();
                a_.jcc(0x84, ok);                 // je
                die_with("runtime error: unwrap() called on None");
                a_.bind(ok);
                movsxd_if_i32(inner);
            } else {
                push_val(t);                      // đẩy rdx (tag) rồi rax (payload)
                std::string dt = expr(c->args[1].get());
                if (!assignable(inner, dt)) fail(c, "unwrap_or cần '" + inner + "', nhận '" + dt + "'");
                bytes({0x50});                    // push rax (giá trị mặc định)
                bytes({0x59});                    // pop rcx
                bytes({0x58});                    // pop rax (payload)
                bytes({0x5A});                    // pop rdx (tag)
                bytes({0x48, 0x83, 0xFA, 0x01});  // cmp rdx, 1
                bytes({0x48, 0x0F, 0x45, 0xC1});  // cmovne rax, rcx
                movsxd_if_i32(inner);
            }
            out = inner;
            return true;
        }
        // unseal_virtue / unseal_error
        need(1);
        std::string t = family(c->args[0].get(), "causality");
        auto parts = type_args_of(t);
        bool virtue = nm == "unseal_virtue";
        std::string inner = virtue ? parts[0] : parts[1];
        if (!is_int(inner)) fail(c, "'" + nm + "' cần Result có kiểu nguyên xác định, nhận '" + t + "'");
        bytes({0x48, 0x83, 0xFA, static_cast<std::uint8_t>(virtue ? 1 : 2)});  // cmp rdx, want
        int ok = a_.new_label();
        a_.jcc(0x84, ok);
        die_with(virtue ? "runtime error: unwrap_ok() called on Err" : "runtime error: unwrap_err() called on Ok");
        a_.bind(ok);
        movsxd_if_i32(inner);
        out = inner;
        return true;
    }

    // Hai đối số chuỗi: vào rsi/r8 = vế trái, rdi/r9 = vế phải.
    void two_strings(ast::FuncCallNode* c) {
        std::string a = expr(c->args[0].get());
        if (!is_str(a)) fail(c, "'" + c->qualified_name + "' cần inscription ở đối số 1, nhận '" + a + "'");
        push_val(a);
        std::string b = expr(c->args[1].get());
        if (!is_str(b)) fail(c, "'" + c->qualified_name + "' cần inscription ở đối số 2, nhận '" + b + "'");
        bytes({0x48, 0x89, 0xC7});  // mov rdi, rax
        bytes({0x49, 0x89, 0xD1});  // mov r9, rdx
        bytes({0x5E});              // pop rsi (địa chỉ vế trái)
        bytes({0x41, 0x58});        // pop r8  (độ dài vế trái)
    }

    // Hàm stdlib chuỗi (string::*), khớp ngữ nghĩa native VM (main.cpp).
    bool string_intrinsic(ast::FuncCallNode* c, std::string& out) {
        const std::string& q = c->qualified_name;
        // Tên công khai (xem docs/NAMES.md) ánh xạ về tên nội bộ cũ để giữ nguyên thân hàm.
        static const std::map<std::string, std::string> pub_to_internal = {
            {"chain<->cardinality", "str_len"}, {"chain<->rune_fusion", "str_concat"},
            {"chain<->concordance", "str_eq"}, {"chain<->fragment", "substr"},
            {"chain<->seek_rune", "index_of"}, {"chain<->rune_at", "char_at"}, {"chain<->rune_from", "char_from"},
            {"origin_integer<->to_inscription", "int_to_str"}};
        if (q.rfind("chain<->", 0) != 0 && q != "origin_integer<->to_inscription") return false;
        auto found = pub_to_internal.find(q);
        if (found == pub_to_internal.end()) fail(c, "hàm '" + q + "' chưa được hỗ trợ khi biên dịch native");
        const std::string nm = found->second;
        auto need = [&](std::size_t k) {
            if (c->args.size() != k) fail(c, "'" + q + "' cần " + std::to_string(k) + " đối số, nhận " + std::to_string(c->args.size()));
        };
        if (nm == "int_to_str") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "'" + q + "' cần số nguyên, nhận '" + t + "'");
            if (t == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
            a_.call(L_int_to_str_);
            out = "inscription";
            return true;
        }
        if (nm == "char_from") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "'" + q + "' cần số nguyên, nhận '" + t + "'");
            if (t == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
            a_.call(L_char_from_);
            out = "inscription";
            return true;
        }
        if (nm == "str_len") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_str(t)) fail(c, "'" + q + "' cần inscription, nhận '" + t + "'");
            bytes({0x48, 0x89, 0xD0});  // mov rax, rdx (độ dài)
            out = "origin_integer32";
            return true;
        }
        if (nm == "str_concat") {
            need(2);
            two_strings(c);
            a_.call(L_str_concat_);
            out = "inscription";
            return true;
        }
        if (nm == "index_of") {
            need(2);
            two_strings(c);
            a_.call(L_str_index_);
            out = "origin_integer32";
            return true;
        }
        if (nm == "str_eq") {
            need(2);
            two_strings(c);
            // Cùng độ dài rồi so từng byte (repe cmpsb). Độ dài 0: ZF còn từ phép so sánh độ dài.
            int ne = a_.new_label();
            int done = a_.new_label();
            bytes({0x4D, 0x39, 0xC8});  // cmp r8, r9
            a_.jcc(0x85, ne);           // jne
            bytes({0x4C, 0x89, 0xC1});  // mov rcx, r8
            bytes({0xF3, 0xA6});        // repe cmpsb
            bytes({0x0F, 0x94, 0xC0});  // sete al
            bytes({0x0F, 0xB6, 0xC0});  // movzx eax, al
            a_.jmp(done);
            a_.bind(ne);
            bytes({0x31, 0xC0});        // xor eax, eax
            a_.bind(done);
            out = "origin_integer32";
            return true;
        }
        if (nm == "substr") {
            need(2);
            std::string t = expr(c->args[0].get());
            if (!is_str(t)) fail(c, "'" + q + "' cần inscription, nhận '" + t + "'");
            push_val(t);
            std::string st = expr(c->args[1].get());
            if (!is_int(st)) fail(c, "chỉ số của substr cần số nguyên, nhận '" + st + "'");
            if (st == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
            bytes({0x48, 0x89, 0xC1});  // mov rcx, rax (start)
            bytes({0x58});              // pop rax (địa chỉ)
            bytes({0x5A});              // pop rdx (độ dài)
            // Kẹp start vào [0, len] như VM.
            int ok1 = a_.new_label();
            int ok2 = a_.new_label();
            bytes({0x48, 0x85, 0xC9});  // test rcx, rcx
            a_.jcc(0x89, ok1);          // jns
            bytes({0x31, 0xC9});        // xor ecx, ecx
            a_.bind(ok1);
            bytes({0x48, 0x39, 0xD1});  // cmp rcx, rdx
            a_.jcc(0x86, ok2);          // jbe
            bytes({0x48, 0x89, 0xD1});  // mov rcx, rdx
            a_.bind(ok2);
            bytes({0x48, 0x01, 0xC8});  // add rax, rcx
            bytes({0x48, 0x29, 0xCA});  // sub rdx, rcx
            out = "inscription";
            return true;
        }
        // char_at(s, idx): ngoài [0, len) trả 0 như VM.
        need(2);
        std::string t = expr(c->args[0].get());
        if (!is_str(t)) fail(c, "'" + q + "' cần inscription, nhận '" + t + "'");
        push_val(t);
        std::string it = expr(c->args[1].get());
        if (!is_int(it)) fail(c, "chỉ số của char_at cần số nguyên, nhận '" + it + "'");
        if (it == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
        bytes({0x48, 0x89, 0xC1});      // mov rcx, rax (idx)
        bytes({0x58});                  // pop rax (địa chỉ)
        bytes({0x5A});                  // pop rdx (độ dài)
        int zero = a_.new_label();
        int done = a_.new_label();
        bytes({0x48, 0x39, 0xD1});      // cmp rcx, rdx
        a_.jcc(0x83, zero);             // jae (không dấu: idx < 0 cũng vào đây)
        bytes({0x0F, 0xB6, 0x04, 0x08});  // movzx eax, byte [rax+rcx]
        a_.jmp(done);
        a_.bind(zero);
        bytes({0x31, 0xC0});            // xor eax, eax
        a_.bind(done);
        out = "origin_integer32";
        return true;
    }

    // argc/argv/labs và io::*: khớp VM. argc/argv không tính tên chương trình (giống program_args).
    // labs: C symbol trong VM; native có sẵn abs 64-bit tại chỗ vì không có libc.
    bool io_intrinsic(ast::FuncCallNode* c, std::string& out) {
        const std::string nm = c->qualified_name.empty() ? c->name : c->qualified_name;
        if (c->qualified_name.empty() && (funcs_.count(c->name) || externs_.count(c->name))) return false;  // hàm người dùng hoặc extern (FFI) ghi đè intrinsic
        static const std::set<std::string> names = {"invocation_count", "invocation_arguments", "labs", "revelation<->receive_line", "revelation<->read_archive", "revelation<->inscribe_archive", "revelation<->inscribe_bytes", "revelation<->inscribe_heap",
                                                      "revelation<->inscribe_executable", "revelation<->reveal_fault"};
        if (!names.count(nm)) return false;
        const bool argv_op = (nm == "invocation_count" || nm == "invocation_arguments");
        const bool file_op = (nm == "revelation<->read_archive" || nm == "revelation<->inscribe_archive" ||
                              nm == "revelation<->inscribe_bytes" || nm == "revelation<->inscribe_heap" ||
                              nm == "revelation<->inscribe_executable");
        const bool reject = target_ == Target::BareMetalX64 && (argv_op || file_op);
        if (reject) {
            fail(c, "'" + nm + "' chưa được hỗ trợ trên " +
                        std::string(target_ == Target::BareMetalX64 ? "baremetal-x64" : "windows-x64") +
                        (argv_op ? " (cần đối số dòng lệnh)" : " (cần file)"));
        }
        auto need = [&](std::size_t k) {
            if (c->args.size() != k) fail(c, "'" + nm + "' cần " + std::to_string(k) + " đối số, nhận " + std::to_string(c->args.size()));
        };
        if (nm == "invocation_count") {
            need(0);
            if (target_ == Target::WindowsX64) a_.call(L_win_argv_);
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(entry_off_));  // mov rax, [rip+entry]
            bytes({0x48, 0x8B, 0x00});        // mov rax, [rax]        (argc thật)
            bytes({0x48, 0x83, 0xE8, 0x01});  // sub rax, 1            (bỏ tên chương trình)
            out = "origin_integer32";
            return true;
        }
        if (nm == "invocation_arguments") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "argv cần số nguyên, nhận '" + t + "'");
            if (t == "origin_integer32") movsxd_eax();
            if (target_ == Target::WindowsX64) {
                bytes({0x50});                      // push rax (chỉ số i)
                a_.call(L_win_argv_);
                bytes({0x58});                      // pop rax
            }
            bytes({0x48, 0x89, 0xC1});        // mov rcx, rax          (i)
            a_.rip_bss({0x48, 0x8B, 0x35}, static_cast<std::size_t>(entry_off_));  // mov rsi, [rip+entry]
            bytes({0x48, 0x8B, 0x3E});        // mov rdi, [rsi]        (argc thật)
            bytes({0x48, 0x83, 0xEF, 0x01});  // sub rdi, 1            (số đối số người dùng)
            int empty = a_.new_label(), scan = a_.new_label(), done = a_.new_label(), end = a_.new_label();
            bytes({0x48, 0x39, 0xF9});        // cmp rcx, rdi
            a_.jcc(0x83, empty);              // jae: i < 0 (không dấu) hoặc i >= số đối số
            bytes({0x48, 0x8B, 0x44, 0xCE, 0x10});  // mov rax, [rsi+rcx*8+16]  (argv[i+1])
            bytes({0x48, 0x89, 0xC7});        // mov rdi, rax
            bytes({0x31, 0xD2});              // xor edx, edx
            a_.bind(scan);
            bytes({0x80, 0x3C, 0x17, 0x00});  // cmp byte [rdi+rdx], 0
            a_.jcc(0x84, done);               // je
            bytes({0x48, 0xFF, 0xC2});        // inc rdx
            a_.jmp(scan);
            a_.bind(done);
            bytes({0x48, 0x89, 0xF8});        // mov rax, rdi
            a_.jmp(end);
            a_.bind(empty);
            bytes({0x31, 0xC0, 0x31, 0xD2});  // xor eax, eax; xor edx, edx
            a_.bind(end);
            out = "inscription";
            return true;
        }
        if (nm == "labs") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "labs cần số nguyên, nhận '" + t + "'");
            if (t == "origin_integer32") movsxd_eax();
            int pos = a_.new_label();
            bytes({0x48, 0x85, 0xC0});        // test rax, rax
            a_.jcc(0x89, pos);                // jns
            bytes({0x48, 0xF7, 0xD8});        // neg rax
            a_.bind(pos);
            out = "origin_integer32";
            return true;
        }
        if (nm == "revelation<->receive_line") {
            need(0);
            a_.call(L_read_line_);            // rax = địa chỉ, rdx = độ dài (không gồm '\n')
            out = "inscription";
            return true;
        }
        if (nm == "revelation<->read_archive") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_str(t)) fail(c, "revelation<->read_archive cần inscription, nhận '" + t + "'");
            bytes({0x48, 0x89, 0xC6});        // mov rsi, rax
            bytes({0x48, 0x89, 0xD1});        // mov rcx, rdx
            a_.call(L_cstr_);                 // rax = đường dẫn NUL-terminated
            bytes({0x48, 0x89, 0xC7});        // mov rdi, rax
            bytes({0x31, 0xF6});              // xor esi, esi (O_RDONLY)
            bytes({0x31, 0xD2});              // xor edx, edx
            sys_nr(Sys::Open);  // mov eax, 2 (open)
            sys_insn(Sys::Open);
            int nofile = a_.new_label(), sz_ok = a_.new_label(), loop = a_.new_label(), rd_done = a_.new_label(), after = a_.new_label();
            bytes({0x48, 0x85, 0xC0});        // test rax, rax
            a_.jcc(0x88, nofile);             // js: không mở được -> chuỗi rỗng
            bytes({0x49, 0x89, 0xC0});        // mov r8, rax (fd)
            bytes({0x4C, 0x89, 0xC7});        // mov rdi, r8
            bytes({0x31, 0xF6});              // xor esi, esi
            bytes({0xBA, 0x02, 0x00, 0x00, 0x00});  // mov edx, 2 (SEEK_END)
            sys_nr(Sys::Lseek);  // mov eax, 8 (lseek)
            sys_insn(Sys::Lseek);
            bytes({0x49, 0x89, 0xC1});        // mov r9, rax (kích thước)
            bytes({0x4C, 0x89, 0xC7});        // mov rdi, r8
            bytes({0x31, 0xF6});              // xor esi, esi
            bytes({0x31, 0xD2});              // xor edx, edx (SEEK_SET)
            sys_nr(Sys::Lseek);
            sys_insn(Sys::Lseek);
            bytes({0x4D, 0x85, 0xC9});        // test r9, r9
            a_.jcc(0x89, sz_ok);              // jns
            bytes({0x45, 0x31, 0xC9});        // xor r9d, r9d
            a_.bind(sz_ok);
            bytes({0x41, 0x51});              // push r9
            bytes({0x41, 0x50});              // push r8
            bytes({0x49, 0x8D, 0x41, 0x01});  // lea rax, [r9+1]
            a_.call(L_raw_alloc_);
            bytes({0x41, 0x58});              // pop r8
            bytes({0x41, 0x59});              // pop r9
            bytes({0x49, 0x89, 0xC2});        // mov r10, rax (con trỏ ghi)
            bytes({0x50});                    // push rax (buf)
            bytes({0x41, 0x51});              // push r9  (kích thước)
            a_.bind(loop);
            bytes({0x4D, 0x85, 0xC9});        // test r9, r9
            a_.jcc(0x84, rd_done);            // jz
            bytes({0x4C, 0x89, 0xC7});        // mov rdi, r8
            bytes({0x4C, 0x89, 0xD6});        // mov rsi, r10
            bytes({0x4C, 0x89, 0xCA});        // mov rdx, r9
            sys_nr(Sys::Read);              // xor eax, eax (read)
            sys_insn(Sys::Read);
            bytes({0x48, 0x85, 0xC0});        // test rax, rax
            a_.jcc(0x8E, rd_done);            // jle: EOF hoặc lỗi
            bytes({0x49, 0x01, 0xC2});        // add r10, rax
            bytes({0x49, 0x29, 0xC1});        // sub r9, rax
            a_.jmp(loop);
            a_.bind(rd_done);
            bytes({0x59});                    // pop rcx (kích thước)
            bytes({0x4C, 0x29, 0xC9});        // sub rcx, r9 (số byte đã đọc)
            bytes({0x58});                    // pop rax (buf)
            bytes({0x48, 0x89, 0xCA});        // mov rdx, rcx
            bytes({0x50, 0x52});              // push rax; push rdx
            bytes({0x4C, 0x89, 0xC7});        // mov rdi, r8
            sys_nr(Sys::Close);  // mov eax, 3 (close)
            sys_insn(Sys::Close);
            bytes({0x5A, 0x58});              // pop rdx; pop rax
            a_.jmp(after);
            a_.bind(nofile);
            bytes({0x31, 0xC0, 0x31, 0xD2});  // xor eax, eax; xor edx, edx
            a_.bind(after);
            out = "inscription";
            return true;
        }
        // revelation<->reveal_fault(s): ghi đúng các byte của s ra stderr (fd 2) bằng write, KHÔNG mở/cắt tệp
        // (để nhiều thông báo liên tiếp không ghi đè nhau khi stderr chuyển hướng vào tệp). Trả 1.
        if (nm == "revelation<->reveal_fault") {
            need(1);
            std::string t0 = expr(c->args[0].get());
            if (!is_str(t0)) fail(c, "revelation<->reveal_fault cần inscription ở đối số 1, nhận '" + t0 + "'");
            bytes({0x50, 0x52});                    // push rax (buf); push rdx (len)
            bytes({0x4C, 0x8B, 0x54, 0x24, 0x08});  // mov r10, [rsp+8] (buf)
            bytes({0x4C, 0x8B, 0x0C, 0x24});        // mov r9, [rsp]    (len)
            bytes({0x41, 0xB8, 0x02, 0x00, 0x00, 0x00});  // mov r8d, 2 (stderr)
            a_.call(L_write_all_);
            bytes({0x48, 0x83, 0xC4, 0x10});        // add rsp, 16
            bytes({0xB8, 0x01, 0x00, 0x00, 0x00});  // mov eax, 1
            out = "origin_integer32";
            return true;
        }
        // revelation<->inscribe_archive(path, content) và revelation<->inscribe_bytes(path, arr): trả 1 nếu ghi đủ, 0 nếu lỗi.
        // Ngăn xếp khi vào emit_open_write: [len][buf][plen][paddr].
        // exec: thêm chmod(path, 0755) sau open (C++ write_executable đặt 0755 sau khi ghi). rdi còn nguyên là đường dẫn.
        auto emit_open_write = [&](bool exec) {
            int bad = a_.new_label(), end = a_.new_label();
            bytes({0x48, 0x8B, 0x74, 0x24, 0x18});  // mov rsi, [rsp+24]
            bytes({0x48, 0x8B, 0x4C, 0x24, 0x10});  // mov rcx, [rsp+16]
            a_.call(L_cstr_);                       // rax = đường dẫn NUL-terminated
            bytes({0x48, 0x89, 0xC7});              // mov rdi, rax
            bytes({0xBE, 0x41, 0x02, 0x00, 0x00});  // mov esi, 0x241 (O_WRONLY|O_CREAT|O_TRUNC)
            bytes({0xBA, 0xA4, 0x01, 0x00, 0x00});  // mov edx, 0644
            sys_nr(Sys::Open);  // mov eax, 2 (open)
            sys_insn(Sys::Open);
            bytes({0x48, 0x85, 0xC0});              // test rax, rax
            a_.jcc(0x88, bad);                      // js
            bytes({0x49, 0x89, 0xC0});              // mov r8, rax (fd)
            if (exec) {
                bytes({0xBE, 0xED, 0x01, 0x00, 0x00});  // mov esi, 0755
                sys_nr(Sys::Chmod);                     // mov eax, 90 (chmod)
                sys_insn(Sys::Chmod);
            }
            bytes({0x4C, 0x8B, 0x54, 0x24, 0x08});  // mov r10, [rsp+8] (buf)
            bytes({0x4C, 0x8B, 0x0C, 0x24});        // mov r9, [rsp]    (len)
            a_.call(L_write_all_);
            bytes({0x50});                          // push rax
            bytes({0x4C, 0x89, 0xC7});              // mov rdi, r8
            sys_nr(Sys::Close);  // mov eax, 3 (close)
            sys_insn(Sys::Close);
            bytes({0x58});                          // pop rax
            bytes({0x48, 0x83, 0xC4, 0x20});        // add rsp, 32
            a_.jmp(end);
            a_.bind(bad);
            bytes({0x31, 0xC0});                    // xor eax, eax
            bytes({0x48, 0x83, 0xC4, 0x20});        // add rsp, 32
            a_.bind(end);
        };
        if (nm == "revelation<->inscribe_archive") {
            need(2);
            std::string t0 = expr(c->args[0].get());
            if (!is_str(t0)) fail(c, "revelation<->inscribe_archive cần inscription ở đối số 1, nhận '" + t0 + "'");
            bytes({0x50, 0x52});                    // push rax; push rdx (đường dẫn)
            std::string t1 = expr(c->args[1].get());
            if (!is_str(t1)) fail(c, "revelation<->inscribe_archive cần inscription ở đối số 2, nhận '" + t1 + "'");
            bytes({0x50, 0x52});                    // push rax; push rdx (nội dung)
            emit_open_write(false);
            out = "origin_integer32";
            return true;
        }
        // revelation<->inscribe_heap(path, h): lấy base và độ dài từ mô tả heap (giống spatial_measure),
        // rồi đóng gói như inscribe_bytes (mỗi phần tử phải 0..255).
        if (nm == "revelation<->inscribe_heap") {
            need(2);
            std::string t0 = expr(c->args[0].get());
            if (!is_str(t0)) fail(c, "revelation<->inscribe_heap cần inscription ở đối số 1, nhận '" + t0 + "'");
            bytes({0x50, 0x52});                        // push rax; push rdx (đường dẫn)
            std::string t1 = expr(c->args[1].get());
            if (!is_heap(t1)) fail(c, "revelation<->inscribe_heap cần heap ở đối số 2, nhận '" + t1 + "'");
            bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax (base)
            emit_hdr_mask();
            bytes({0x49, 0x8B, 0x40, 0x08});            // mov rax, [r8+8] (hi)
            bytes({0x49, 0x2B, 0x00});                  // sub rax, [r8]   (lo)
            bytes({0x48, 0xC1, 0xE8, 0x02});            // shr rax, 2
            bytes({0x48, 0x89, 0xC1});                  // mov rcx, rax (số phần tử)
            a_.call(L_pack_);                           // rax = buf byte, rdx = 1 nếu mọi phần tử 0..255
            int bad17 = a_.new_label(), end17 = a_.new_label();
            bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
            a_.jcc(0x84, bad17);                        // jz: có phần tử ngoài 0..255 -> không ghi gì
            bytes({0x50, 0x51});                        // push rax (buf); push rcx (len)
            emit_open_write(false);
            a_.jmp(end17);
            a_.bind(bad17);
            bytes({0x48, 0x83, 0xC4, 0x10});            // add rsp, 16 (bỏ đường dẫn)
            bytes({0x31, 0xC0});                        // xor eax, eax
            a_.bind(end17);
            out = "origin_integer32";
            return true;
        }
        if (nm == "revelation<->inscribe_executable") {
            need(2);
            std::string t0 = expr(c->args[0].get());
            if (!is_str(t0)) fail(c, "revelation<->inscribe_executable cần inscription ở đối số 1, nhận '" + t0 + "'");
            bytes({0x50, 0x52});                        // push rax; push rdx (đường dẫn)
            std::string t1 = expr(c->args[1].get());
            if (!is_heap(t1)) fail(c, "revelation<->inscribe_executable cần heap ở đối số 2, nhận '" + t1 + "'");
            bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax (base)
            emit_hdr_mask();
            bytes({0x49, 0x8B, 0x40, 0x08});            // mov rax, [r8+8] (hi)
            bytes({0x49, 0x2B, 0x00});                  // sub rax, [r8]   (lo)
            bytes({0x48, 0xC1, 0xE8, 0x02});            // shr rax, 2
            bytes({0x48, 0x89, 0xC1});                  // mov rcx, rax (số phần tử)
            a_.call(L_pack_);                           // rax = buf byte, rdx = 1 nếu mọi phần tử 0..255
            int bad17 = a_.new_label(), end17 = a_.new_label();
            bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
            a_.jcc(0x84, bad17);                        // jz: có phần tử ngoài 0..255 -> không ghi gì
            bytes({0x50, 0x51});                        // push rax (buf); push rcx (len)
            emit_open_write(true);
            a_.jmp(end17);
            a_.bind(bad17);
            bytes({0x48, 0x83, 0xC4, 0x10});            // add rsp, 16 (bỏ đường dẫn)
            bytes({0x31, 0xC0});                        // xor eax, eax
            a_.bind(end17);
            out = "origin_integer32";
            return true;
        }
        // revelation<->inscribe_bytes
        need(2);
        std::string t0 = expr(c->args[0].get());
        if (!is_str(t0)) fail(c, "revelation<->inscribe_bytes cần inscription ở đối số 1, nhận '" + t0 + "'");
        bytes({0x50, 0x52});                        // push rax; push rdx (đường dẫn)
        push_array_arg(c, 1);                       // push base; push len
        bytes({0x59, 0x5E});                        // pop rcx (len); pop rsi (base)
        a_.call(L_pack_);                           // rax = buf byte, rdx = 1 nếu mọi phần tử 0..255
        int bad16 = a_.new_label(), end = a_.new_label();
        bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
        a_.jcc(0x84, bad16);                        // jz: có phần tử ngoài 0..255 -> không ghi gì
        bytes({0x50, 0x51});                        // push rax (buf); push rcx (len)
        emit_open_write(false);
        a_.jmp(end);
        a_.bind(bad16);
        bytes({0x48, 0x83, 0xC4, 0x10});            // add rsp, 16
        bytes({0x31, 0xC0});                        // xor eax, eax
        a_.bind(end);
        out = "origin_integer32";
        return true;
    }

    // Bộ nhớ heap: genesis_memory(n) cấp n phần tử i32 (zero); akashic_read/write truy cập phần tử
    // với kiểm tra biên theo mô tả; spatial_measure cho số phần tử; manifest giải phóng.
    bool heap_builtin(ast::FuncCallNode* c, std::string& out) {
        const std::string& nm = c->name;
        static const std::set<std::string> names = {"genesis_memory", "akashic_read", "akashic_write", "spatial_measure", "manifest"};
        if (!c->qualified_name.empty() || !names.count(nm)) return false;
        auto need = [&](std::size_t k) {
            if (c->args.size() != k) fail(c, "'" + nm + "' cần " + std::to_string(k) + " đối số, nhận " + std::to_string(c->args.size()));
        };
        const std::string ptr_t = "spatial_link_core_to origin_integer32";
        if (nm == "genesis_memory") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "genesis_memory cần số nguyên, nhận '" + t + "'");
            if (t == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
            bytes({0x48, 0xC1, 0xE0, 0x02});                          // shl rax, 2 (n * 4 byte)
            a_.call(L_raw_alloc_);                                    // rax = địa chỉ, rdx = mô tả
            out = "heap";
            return true;
        }
        if (nm == "spatial_measure") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_heap(t)) fail(c, "spatial_measure cần heap, nhận '" + t + "'");
            emit_hdr_mask();
            bytes({0x49, 0x8B, 0x40, 0x08});  // mov rax, [r8+8]  (hi)
            bytes({0x49, 0x2B, 0x00});        // sub rax, [r8]    (lo)
            bytes({0x48, 0xC1, 0xE8, 0x02});  // shr rax, 2
            out = "origin_integer32";
            return true;
        }
        if (nm == "manifest") {
            need(1);
            std::string t = expr(c->args[0].get());
            if (!is_heap(t)) fail(c, "manifest cần heap, nhận '" + t + "'");
            a_.call(L_raw_free_);
            out = "nihility";
            return true;
        }
        if (nm == "akashic_read") {
            need(2);
            std::string t = expr(c->args[0].get());
            if (!is_heap(t)) fail(c, "akashic_read cần heap, nhận '" + t + "'");
            push_val(ptr_t);                          // đẩy rdx (mô tả) rồi rax (địa chỉ gốc)
            std::string it = expr(c->args[1].get());
            if (!is_int(it)) fail(c, "chỉ số akashic_read cần số nguyên, nhận '" + it + "'");
            if (it == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
            bytes({0x48, 0x89, 0xC1});                // mov rcx, rax (chỉ số)
            bytes({0x58});                            // pop rax (địa chỉ gốc)
            bytes({0x5A});                            // pop rdx (mô tả)
            bytes({0x48, 0x8D, 0x04, 0x88});          // lea rax, [rax+rcx*4]
            check_access("akashic_read");
            bytes({0x48, 0x63, 0x00});                // movsxd rax, dword [rax]
            out = "origin_integer32";
            return true;
        }
        // akashic_write(heap, chỉ số, giá trị)
        need(3);
        std::string t = expr(c->args[0].get());
        if (!is_heap(t)) fail(c, "akashic_write cần heap, nhận '" + t + "'");
        push_val(ptr_t);
        std::string it = expr(c->args[1].get());
        if (!is_int(it)) fail(c, "chỉ số akashic_write cần số nguyên, nhận '" + it + "'");
        if (it == "origin_integer32") bytes({0x48, 0x63, 0xC0});  // movsxd rax, eax
        bytes({0x50});                                            // push rax (chỉ số)
        std::string vt = expr(c->args[2].get());
        if (!is_int(vt)) fail(c, "giá trị akashic_write cần số nguyên, nhận '" + vt + "'");
        bytes({0x48, 0x89, 0xC6});                                // mov rsi, rax (giá trị)
        bytes({0x59});                                            // pop rcx (chỉ số)
        bytes({0x58});                                            // pop rax (địa chỉ gốc)
        bytes({0x5A});                                            // pop rdx (mô tả)
        bytes({0x48, 0x8D, 0x04, 0x88});                          // lea rax, [rax+rcx*4]
        check_access("akashic_write");
        bytes({0x89, 0x30});                                      // mov [rax], esi
        bytes({0x31, 0xC0});                                      // xor eax, eax (kết quả 0)
        out = "nihility";
        return true;
    }

    // In một giá trị (không xuống dòng): chuỗi ghi trực tiếp, số và con trỏ in thập phân.
    void print_value(ast::Node* arg) {
        std::string t = expr(arg);
        if (is_str(t)) {
            // rax = địa chỉ, rdx = độ dài: write(1, rax, rdx).
            bytes({0x48, 0x89, 0xC6});        // mov rsi, rax
            bytes({0xBF, 0x01, 0x00, 0x00, 0x00});  // mov edi, 1
            sys_nr(Sys::Write);  // mov eax, 1 (write)
            sys_insn(Sys::Write);              // syscall
            return;
        }
        if (is_flt(t)) {
            print_float(t);
            return;
        }
        if (!is_scalar(t) && !is_ptr(t)) fail(arg, "revelation() không hỗ trợ kiểu '" + t + "' khi biên dịch native");
        if (is_u32(t)) zext_eax();  // in như số không dấu (giá trị đã 0..2^32-1)
        a_.call(is_u64(t) ? L_print_uint_ : L_print_int_);
    }

    // In số thực (revelation/akashic_record): cố định 6 chữ số thập phân, làm tròn nửa ra xa 0.
    // Phần nguyên P = trunc(|x|) (chính xác); phần lẻ |x| - P là phép trừ chính xác, nhân 10^6 rồi làm tròn.
    // Bit dấu và P == F == 0: không in dấu (-0.0 và -1e-9 đều in 0.000000). nan, inf, -inf in đúng chữ.
    // |x| >= 2^63 báo lỗi lúc chạy (không vừa phần nguyên 64 bit), không in sai âm thầm.
    // rax = bit pattern của t (f32 ở 32 bit thấp).
    void print_float(const std::string& t) {
        auto dbits = [](double d) {
            std::uint64_t b = 0;
            std::memcpy(&b, &d, 8);
            return static_cast<std::int64_t>(b);
        };
        auto write_data = [&](const std::string& s) {  // ghi hằng chuỗi ra stdout
            a_.lea_rsi_data(a_.data_string(s));
            bytes({0xBA}); a_.imm32(static_cast<std::int32_t>(s.size()));  // mov edx, len
            bytes({0xBF}); a_.imm32(1);                                    // mov edi, 1
            sys_nr(Sys::Write);
            sys_insn(Sys::Write);
        };
        auto write_regs = [&]() {  // rax = địa chỉ, rdx = độ dài
            bytes({0x48, 0x89, 0xC6});              // mov rsi, rax
            bytes({0xBF, 0x01, 0x00, 0x00, 0x00});  // mov edi, 1
            sys_nr(Sys::Write);
            sys_insn(Sys::Write);
        };
        const int L_nan = a_.new_label(), L_inf = a_.new_label(), L_pinf = a_.new_label();
        const int L_nomin = a_.new_label(), L_ok = a_.new_label(), L_end = a_.new_label();
        const int L_nocarry = a_.new_label();
        if (t == "astral_float32") {
            bytes({0x66, 0x0F, 0x6E, 0xC0});        // movd xmm0, eax
            bytes({0xF3, 0x0F, 0x5A, 0xC0});        // cvtss2sd xmm0, xmm0
            bytes({0x66, 0x48, 0x0F, 0x7E, 0xC0});  // movq rax, xmm0
        }
        bytes({0x49, 0x89, 0xC0});              // mov r8, rax
        bytes({0x49, 0xC1, 0xE8, 0x3F});        // shr r8, 63  (r8 = bit dấu)
        bytes({0x48, 0x89, 0xC1});              // mov rcx, rax
        bytes({0x48, 0x0F, 0xBA, 0xF1, 0x3F});  // btr rcx, 63 (rcx = |x|)
        bytes({0x48, 0xBA}); a_.imm64(static_cast<std::int64_t>(0x7FF0000000000000ULL));  // movabs rdx, +inf
        bytes({0x48, 0x39, 0xD1});              // cmp rcx, rdx
        a_.jcc(0x87, L_nan);                    // ja: |x| > inf (NaN)
        a_.jcc(0x84, L_inf);                    // je: |x| == inf
        bytes({0x48, 0xBA}); a_.imm64(f64_bits(9223372036854775808.0));  // 2^63
        bytes({0x48, 0x39, 0xD1});              // cmp rcx, rdx
        a_.jcc(0x82, L_ok);                     // jb: |x| < 2^63
        die_with("runtime error: số thực ngoài dải khi in (|x| >= 2^63)");
        a_.bind(L_ok);
        // P = trunc(|x|) (rax); phần lẻ = |x| - P (xmm0), trong [0, 1)
        bytes({0x66, 0x48, 0x0F, 0x6E, 0xC1});  // movq xmm0, rcx
        bytes({0xF2, 0x48, 0x0F, 0x2C, 0xC0});  // cvttsd2si rax, xmm0
        bytes({0xF2, 0x48, 0x0F, 0x2A, 0xC8});  // cvtsi2sd xmm1, rax
        bytes({0xF2, 0x0F, 0x5C, 0xC1});        // subsd xmm0, xmm1
        // F = trunc(phần lẻ * 10^6 + 0.5) (rcx), trong [0, 10^6]
        bytes({0x48, 0xBA}); a_.imm64(dbits(1e6));
        bytes({0x66, 0x48, 0x0F, 0x6E, 0xCA});  // movq xmm1, rdx
        bytes({0xF2, 0x0F, 0x59, 0xC1});        // mulsd xmm0, xmm1
        bytes({0x48, 0xBA}); a_.imm64(dbits(0.5));
        bytes({0x66, 0x48, 0x0F, 0x6E, 0xCA});  // movq xmm1, rdx
        bytes({0xF2, 0x0F, 0x58, 0xC1});        // addsd xmm0, xmm1
        bytes({0xF2, 0x48, 0x0F, 0x2C, 0xC8});  // cvttsd2si rcx, xmm0
        // F == 10^6: nhớ vào P
        bytes({0x48, 0x81, 0xF9}); a_.imm32(1000000);  // cmp rcx, 10^6
        a_.jcc(0x85, L_nocarry);                       // jne
        bytes({0x31, 0xC9});                           // xor ecx, ecx
        bytes({0x48, 0xFF, 0xC0});                     // inc rax
        a_.bind(L_nocarry);
        // in dấu khi bit dấu = 1 và (P, F) khác 0: r8 &= ((P | F) != 0)
        bytes({0x48, 0x89, 0xC2});              // mov rdx, rax
        bytes({0x48, 0x09, 0xCA});              // or rdx, rcx
        bytes({0x0F, 0x95, 0xC2});              // setnz dl
        bytes({0x48, 0x0F, 0xB6, 0xD2});        // movzx rdx, dl
        bytes({0x49, 0x21, 0xD0});              // and r8, rdx
        bytes({0x51});                          // push rcx (F)
        bytes({0x50});                          // push rax (P)
        bytes({0x4D, 0x85, 0xC0});              // test r8, r8
        a_.jcc(0x84, L_nomin);
        write_data("-");
        a_.bind(L_nomin);
        bytes({0x58});                          // pop rax (P)
        a_.call(L_int_to_str_);                 // rax = địa chỉ, rdx = độ dài
        write_regs();
        write_data(".");
        bytes({0x58});                          // pop rax (F)
        bytes({0x48, 0x05}); a_.imm32(1000000); // add rax, 10^6: 7 chữ số, bỏ chữ số đầu
        a_.call(L_int_to_str_);
        bytes({0x48, 0xFF, 0xC0});              // inc rax
        bytes({0x48, 0xFF, 0xCA});              // dec rdx
        write_regs();
        a_.jmp(L_end);
        a_.bind(L_nan);
        write_data("nan");
        a_.jmp(L_end);
        a_.bind(L_inf);
        bytes({0x4D, 0x85, 0xC0});              // test r8, r8
        a_.jcc(0x84, L_pinf);
        write_data("-inf");
        a_.jmp(L_end);
        a_.bind(L_pinf);
        write_data("inf");
        a_.bind(L_end);
    }

    // Đẩy một mảng làm đối số: con trỏ tới phần tử, rồi độ dài.
    void push_array_arg(ast::FuncCallNode* c, std::size_t i) {
        ast::Node* arg = c->args[i].get();
        if (arg->kind == ast::NodeKind::FuncCall) {
            eval_array_call(arg);
            bytes({0x50});  // push rax (con trỏ)
            bytes({0x52});  // push rdx (độ dài)
            return;
        }
        if (arg->kind != ast::NodeKind::Identifier) fail(arg, "đối số mảng phải là tên một mảng array[origin_integer32] hoặc lời gọi hàm trả về mảng");
        const std::string& name = static_cast<ast::IdentifierNode*>(arg)->name;
        Local* l = find_local(name);
        if (!l || !is_arr(l->type)) fail(arg, "đối số '" + name + "' không phải mảng array[origin_integer32]");
        if (l->global) {
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(l->disp));  // lea rax, [rip+bss]
        } else if (l->dyn) {
            bytes({0x48, 0x8B, 0x85});  // mov rax, [rbp+base]
            a_.imm32(static_cast<std::int32_t>(l->disp));
        } else {
            lea_local(l->disp);
        }
        bytes({0x50});  // push rax
        if (l->dyn) {
            bytes({0x48, 0x8B, 0x85});  // mov rax, [rbp+len]
            a_.imm32(static_cast<std::int32_t>(l->len_disp));
        } else {
            mov_rax_imm(l->len);
        }
        bytes({0x50});  // push rax
    }

    // ------------------------------------------------------- runtime ----
    // Helper (không phải routine): gen_runtime.py mở rộng inl_* tại chỗ gọi; imm64 ghi 8 byte little-endian.
    void imm64(std::uint64_t v) {
        bytes({static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v >> 16),
               static_cast<std::uint8_t>(v >> 24), static_cast<std::uint8_t>(v >> 32), static_cast<std::uint8_t>(v >> 40),
               static_cast<std::uint8_t>(v >> 48), static_cast<std::uint8_t>(v >> 56)});
    }

    // mmap ẩn danh NORESERVE: vào không có gì; ra rax = địa chỉ vùng (nhảy tới oom nếu lỗi).
    void inl_mmap_anon(std::uint64_t size, int oom) {
        bytes({0x48, 0xBE});                    // mov rsi, size (imm64)
        imm64(size);
        bytes({0x31, 0xFF});                    // xor edi, edi
        bytes({0xBA});                          // mov edx, 3 (PROT_READ|PROT_WRITE)
        a_.imm32(3);
        bytes({0x41, 0xBA});                    // mov r10d, MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE
        a_.imm32(0x4022);
        bytes({0x49, 0xC7, 0xC0});              // mov r8, -1
        a_.imm32(-1);
        bytes({0x45, 0x31, 0xC9});              // xor r9d, r9d
        sys_nr(Sys::Mmap);
        sys_insn(Sys::Mmap);
        bytes({0x48, 0x3D});                    // cmp rax, -4095
        a_.imm32(-4095);
        a_.jcc(0x83, oom);                      // jae: lỗi mmap
    }

    void emit_print_int() {
        inl_print_int_fd(L_print_int_, 1);
        inl_print_int_fd(L_print_int_err_, 2);
    }

    // In số có dấu (không xuống dòng) ra fd 1 hoặc 2. Vào: rax = giá trị.
    void inl_print_int_fd(int label, std::uint8_t fd) {
        a_.bind(label);
        bytes({0x48, 0x81, 0xEC});  // sub rsp, 32
        a_.imm32(32);
        bytes({0x45, 0x31, 0xC9});  // xor r9d, r9d (cờ dấu)
        test_rax();
        int pos = a_.new_label();
        a_.jcc(0x89, pos);          // jns
        bytes({0x48, 0xF7, 0xD8});  // neg rax
        bytes({0x41, 0xB9});        // mov r9d, 1
        a_.imm32(1);
        a_.bind(pos);
        bytes({0x48, 0x89, 0xE6});  // mov rsi, rsp
        bytes({0x48, 0x83, 0xC6, 0x20});  // add rsi, 32
        bytes({0x48, 0xC7, 0xC1});  // mov rcx, 10
        a_.imm32(10);
        int digit = a_.new_label();
        a_.bind(digit);
        bytes({0x31, 0xD2});        // xor edx, edx
        bytes({0x48, 0xF7, 0xF1});  // div rcx
        bytes({0x80, 0xC2, 0x30});  // add dl, '0'
        bytes({0x48, 0xFF, 0xCE});  // dec rsi
        bytes({0x88, 0x16});        // mov [rsi], dl
        test_rax();
        a_.jcc(0x85, digit);        // jnz
        int nosign = a_.new_label();
        bytes({0x4D, 0x85, 0xC9});  // test r9, r9
        a_.jcc(0x84, nosign);       // jz
        bytes({0x48, 0xFF, 0xCE});  // dec rsi
        bytes({0xC6, 0x06, 0x2D});  // mov byte [rsi], '-'
        a_.bind(nosign);
        bytes({0x48, 0x8D, 0x54, 0x24, 0x20});  // lea rdx, [rsp+32]
        bytes({0x48, 0x29, 0xF2});              // sub rdx, rsi
        sys_nr(Sys::Write);  // mov eax, 1
        bytes({0xBF, fd, 0x00, 0x00, 0x00});  // mov edi, fd
        sys_insn(Sys::Write);                    // syscall
        bytes({0x48, 0x81, 0xC4});              // add rsp, 32
        a_.imm32(32);
        bytes({0xC3});
    }

    // In số nguyên không dấu 64 bit (chỉ khác print_int: không xét dấu, không in '-').
    void emit_print_uint() {
        // Vào: rax = giá trị không dấu 64 bit. In số thập phân không dấu (không xuống dòng).
        a_.bind(L_print_uint_);
        bytes({0x48, 0x81, 0xEC});  // sub rsp, 32
        a_.imm32(32);
        bytes({0x45, 0x31, 0xC9});  // xor r9d, r9d (không dùng: không có dấu)
        bytes({0x48, 0x89, 0xE6});  // mov rsi, rsp
        bytes({0x48, 0x83, 0xC6, 0x20});  // add rsi, 32
        bytes({0x48, 0xC7, 0xC1});  // mov rcx, 10
        a_.imm32(10);
        int digit = a_.new_label();
        a_.bind(digit);
        bytes({0x31, 0xD2});        // xor edx, edx
        bytes({0x48, 0xF7, 0xF1});  // div rcx
        bytes({0x80, 0xC2, 0x30});  // add dl, '0'
        bytes({0x48, 0xFF, 0xCE});  // dec rsi
        bytes({0x88, 0x16});        // mov [rsi], dl
        test_rax();
        a_.jcc(0x85, digit);        // jnz
        bytes({0x48, 0x8D, 0x54, 0x24, 0x20});  // lea rdx, [rsp+32]
        bytes({0x48, 0x29, 0xF2});              // sub rdx, rsi
        sys_nr(Sys::Write);  // mov eax, 1
        bytes({0xBF, 0x01, 0x00, 0x00, 0x00});  // mov edi, 1
        sys_insn(Sys::Write);                    // syscall
        bytes({0x48, 0x81, 0xC4});              // add rsp, 32
        a_.imm32(32);
        bytes({0xC3});
    }

    // Danh sách trống của pool (baremetal và Windows). Linux dùng cùng trình tự inline trong emit_raw_*
    // (gen_runtime.py chỉ đọc emit_*, không đọc helper này).
    // pool_fit_scan: vào rsi = cỡ dữ liệu (bội 16, >= 16). Tìm khối đầu tiên có kích thước >= rsi (first-fit);
    // dư >= 16 byte thì cắt: phần dư nằm ngay chỗ khối cũ trong danh sách. Ra: rax = địa chỉ dữ liệu, nhảy tới
    // gotd. Không có khối đủ cỡ thì nhảy tới nofit.
    void pool_fit_scan(long head, int nofit, int gotd) {
        int scan = a_.new_label(), found = a_.new_label(), nosplit = a_.new_label(), link = a_.new_label();
        int sethead = a_.new_label(), take = a_.new_label();
        a_.rip_bss({0x4C, 0x8B, 0x05}, static_cast<std::size_t>(head));  // mov r8, [head]
        bytes({0x31, 0xFF});                        // xor edi, edi (khối trước)
        a_.bind(scan);
        bytes({0x4D, 0x85, 0xC0});                  // test r8, r8
        a_.jcc(0x84, nofit);                        // jz: không có khối đủ cỡ
        bytes({0x49, 0x8B, 0x48, 0x08});            // mov rcx, [r8+8] (kích thước khối)
        bytes({0x48, 0x39, 0xF1});                  // cmp rcx, rsi
        a_.jcc(0x83, found);                        // jae: đủ cỡ
        bytes({0x4C, 0x89, 0xC7});                  // mov rdi, r8
        bytes({0x4D, 0x8B, 0x00});                  // mov r8, [r8] (kế tiếp)
        a_.jmp(scan);
        a_.bind(found);
        bytes({0x49, 0x89, 0xC9});                  // mov r9, rcx
        bytes({0x49, 0x29, 0xF1});                  // sub r9, rsi (phần dư)
        bytes({0x49, 0x83, 0xF9, 0x10});            // cmp r9, 16
        a_.jcc(0x82, nosplit);                      // jb: dư dưới 16 byte thì lấy nguyên khối
        bytes({0x4D, 0x8D, 0x14, 0x30});            // lea r10, [r8+rsi] (khối dư)
        bytes({0x49, 0x8B, 0x00});                  // mov rax, [r8] (kế tiếp)
        bytes({0x49, 0x89, 0x02});                  // mov [r10], rax
        bytes({0x4D, 0x89, 0x4A, 0x08});            // mov [r10+8], r9
        bytes({0x4C, 0x89, 0xD0});                  // mov rax, r10 (thay khối cũ trong danh sách)
        a_.jmp(link);
        a_.bind(nosplit);
        bytes({0x49, 0x8B, 0x00});                  // mov rax, [r8] (kế tiếp)
        a_.bind(link);
        bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
        a_.jcc(0x84, sethead);                      // jz: khối đầu danh sách
        bytes({0x48, 0x89, 0x07});                  // mov [rdi], rax
        a_.jmp(take);
        a_.bind(sethead);
        a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(head));  // mov [head], rax
        a_.bind(take);
        bytes({0x4C, 0x89, 0xC0});                  // mov rax, r8 (địa chỉ dữ liệu)
        a_.jmp(gotd);
    }

    // pool_coalesce: vào rax = địa chỉ dữ liệu A, r8 = header (đã đánh dấu lo = 1). Cỡ S = [r8+16] - 32.
    // Chèn khối vào danh sách trống theo thứ tự địa chỉ, gộp với khối kề trước và kề sau nếu liền kề.
    void pool_coalesce(long head, long hfree) {
        int walk = a_.new_label(), atend = a_.new_label(), insert = a_.new_label(), sethead = a_.new_label();
        int mergecur = a_.new_label(), fin = a_.new_label();
        bytes({0x4D, 0x8B, 0x48, 0x10});            // mov r9, [r8+16] (tổng)
        bytes({0x49, 0x83, 0xE9, 0x20});            // sub r9, 32 (kích thước dữ liệu S)
        a_.rip_bss({0x4C, 0x8B, 0x15}, static_cast<std::size_t>(hfree));  // mov r10, [hfree]
        bytes({0x4D, 0x89, 0x50, 0x10});            // mov [r8+16], r10 (liên kết header vào danh sách trống; tổng đã đọc)
        a_.rip_bss({0x4C, 0x89, 0x05}, static_cast<std::size_t>(hfree));  // mov [hfree], r8
        a_.rip_bss({0x4C, 0x8B, 0x05}, static_cast<std::size_t>(head));  // mov r8, [head]
        bytes({0x31, 0xFF});                        // xor edi, edi (khối trước)
        a_.bind(walk);
        bytes({0x4D, 0x85, 0xC0});                  // test r8, r8
        a_.jcc(0x84, atend);                        // jz
        bytes({0x49, 0x39, 0xC0});                  // cmp r8, rax
        a_.jcc(0x83, atend);                        // jae: khối này có địa chỉ >= A
        bytes({0x4C, 0x89, 0xC7});                  // mov rdi, r8
        bytes({0x4D, 0x8B, 0x00});                  // mov r8, [r8]
        a_.jmp(walk);
        a_.bind(atend);
        bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
        a_.jcc(0x84, insert);                       // jz: không có khối trước
        bytes({0x49, 0x89, 0xFA});                  // mov r10, rdi
        bytes({0x4C, 0x03, 0x57, 0x08});            // add r10, [rdi+8] (cuối khối trước)
        bytes({0x49, 0x39, 0xC2});                  // cmp r10, rax
        a_.jcc(0x85, insert);                       // jne: không kề
        bytes({0x4C, 0x01, 0x4F, 0x08});            // add [rdi+8], r9 (gộp A vào khối trước)
        bytes({0x4E, 0x8D, 0x14, 0x08});            // lea r10, [rax+r9] (cuối khối vừa gộp)
        bytes({0x4D, 0x39, 0xC2});                  // cmp r10, r8
        a_.jcc(0x85, fin);                          // jne: khối sau không kề
        bytes({0x4D, 0x8B, 0x50, 0x08});            // mov r10, [r8+8]
        bytes({0x4C, 0x01, 0x57, 0x08});            // add [rdi+8], r10 (gộp khối sau)
        bytes({0x4D, 0x8B, 0x10});                  // mov r10, [r8]
        bytes({0x4C, 0x89, 0x17});                  // mov [rdi], r10
        a_.jmp(fin);
        a_.bind(insert);
        bytes({0x4C, 0x89, 0x48, 0x08});            // mov [rax+8], r9 (kích thước)
        bytes({0x4C, 0x89, 0x00});                  // mov [rax], r8 (kế tiếp)
        bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
        a_.jcc(0x84, sethead);                      // jz: khối đầu danh sách
        bytes({0x48, 0x89, 0x07});                  // mov [rdi], rax
        a_.jmp(mergecur);
        a_.bind(sethead);
        a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(head));  // mov [head], rax
        a_.bind(mergecur);
        bytes({0x4E, 0x8D, 0x14, 0x08});            // lea r10, [rax+r9]
        bytes({0x4D, 0x39, 0xC2});                  // cmp r10, r8
        a_.jcc(0x85, fin);                          // jne: khối sau không kề
        bytes({0x4D, 0x8B, 0x50, 0x08});            // mov r10, [r8+8]
        bytes({0x4C, 0x01, 0x50, 0x08});            // add [rax+8], r10 (gộp khối sau vào A)
        bytes({0x4D, 0x8B, 0x10});                  // mov r10, [r8]
        bytes({0x4C, 0x89, 0x10});                  // mov [rax], r10
        a_.bind(fin);
    }

    // bare_genesis: vào rax = số byte (> 0). Ra: rax = địa chỉ người dùng, rdx = header (mô tả).
    // Header 32 byte: [0]=lo (đầu vùng người dùng), [8]=hi (lo + số byte yêu cầu),
    // [16]=tổng kích thước mmap (khi đã giải phóng: liên kết danh sách header trống), [24]=gen 16 bit (tăng mỗi lần cấp lại).
    // Con trỏ mang gen ở bit 48..63 của rdx (rdx = H | gen << 48). Người dùng bắt đầu tại +32.
    void emit_raw_alloc() {
        a_.bind(L_raw_alloc_);
        test_rax();
        int bad = a_.new_label();
        int oom = a_.new_label();
        a_.jcc(0x8E, bad);                          // jle
        bytes({0x50});                              // push rax (số byte yêu cầu, lấy lại sau syscall)
        if (target_ == Target::BareMetalX64) {
            // Dữ liệu lấy từ danh sách trống (pool_fit_scan), nếu không thì bump.
            // Header lấy từ danh sách header trống nếu có (gen tăng), nếu không thì bump 32 byte. Con trỏ cũ trỏ tới
            // header đã cấp cho khối khác bị phát hiện qua gen khác; header chưa cấp lại có lo = 1 (use-after-free).
            bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
            bytes({0x48, 0x81, 0xC6});                  // add rsi, 15
            a_.imm32(15);
            bytes({0x48, 0x81, 0xE6});                  // and rsi, -16 (kích thước dữ liệu)
            a_.imm32(-16);
            int hhave = a_.new_label(), dbump = a_.new_label(), hdone = a_.new_label(), dhave = a_.new_label();
            // Header: lấy từ danh sách header đã giải phóng nếu có, nếu không thì bump 32 byte; r11 = địa chỉ header.
            int hbump = a_.new_label(), hgot = a_.new_label();
            a_.rip_bss({0x4C, 0x8B, 0x1D}, static_cast<std::size_t>(bare_hfree_head_));  // mov r11, [hfree]
            bytes({0x4D, 0x85, 0xDB});                  // test r11, r11
            a_.jcc(0x84, hbump);                        // jz: không có header trống
            bytes({0x4D, 0x8B, 0x53, 0x10});            // mov r10, [r11+16] (kế tiếp)
            a_.rip_bss({0x4C, 0x89, 0x15}, static_cast<std::size_t>(bare_hfree_head_));  // mov [hfree], r10
            a_.jmp(hgot);
            a_.bind(hbump);
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(bare_hdr_ptr_));  // mov rax, [hdr_ptr]
            bytes({0x48, 0x85, 0xC0});                  // test rax, rax
            a_.jcc(0x85, hhave);                        // jnz: đã có vùng header
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(bare_heap_base_));  // lea rax, [heap_base]
            a_.bind(hhave);
            bytes({0x48, 0x8D, 0x50, 0x20});            // lea rdx, [rax+32]
            a_.rip_bss({0x48, 0x8D, 0x0D}, static_cast<std::size_t>(bare_heap_base_));  // lea rcx, [heap_base]
            bytes({0x48, 0x81, 0xC1});                  // add rcx, 16 MiB (hết vùng header)
            a_.imm32(0x1000000);
            bytes({0x48, 0x39, 0xCA});                  // cmp rdx, rcx
            a_.jcc(0x87, oom);                          // ja: hết vùng header
            a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(bare_hdr_ptr_));   // mov [hdr_ptr], rdx
            bytes({0x49, 0x89, 0xC3});                  // mov r11, rax (header)
            a_.bind(hgot);
            emit_gen_bump(true);                        // gen của header (tăng khi dùng lại)
            pool_fit_scan(bare_free_head_, dbump, hdone);
            a_.bind(dbump);
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(bare_heap_ptr_));  // mov rax, [heap_ptr]
            bytes({0x48, 0x85, 0xC0});                  // test rax, rax
            a_.jcc(0x85, dhave);                        // jnz: đã có vùng dữ liệu
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(bare_heap_base_));  // lea rax, [heap_base]
            bytes({0x48, 0x05});                        // add rax, 16 MiB (vùng dữ liệu sau vùng header)
            a_.imm32(0x1000000);
            a_.bind(dhave);
            bytes({0x48, 0x8D, 0x14, 0x30});            // lea rdx, [rax+rsi]
            a_.rip_bss({0x48, 0x8D, 0x0D}, static_cast<std::size_t>(bare_heap_end_));   // lea rcx, [heap_end]
            bytes({0x48, 0x39, 0xCA});                  // cmp rdx, rcx
            a_.jcc(0x87, oom);                          // ja: hết heap
            a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(bare_heap_ptr_));   // mov [heap_ptr], rdx
            a_.bind(hdone);
            // Điền header (r11): lo = dữ liệu, hi = dữ liệu + n, tổng = kích thước dữ liệu + 32.
            bytes({0x49, 0x89, 0x03});                  // mov [r11], rax
            bytes({0x48, 0x8B, 0x0C, 0x24});            // mov rcx, [rsp] (số byte yêu cầu)
            bytes({0x4C, 0x8D, 0x0C, 0x08});            // lea r9, [rax+rcx]
            bytes({0x4D, 0x89, 0x4B, 0x08});            // mov [r11+8], r9 (hi)
            bytes({0x4C, 0x8D, 0x4E, 0x20});            // lea r9, [rsi+32]
            bytes({0x4D, 0x89, 0x4B, 0x10});            // mov [r11+16], r9 (tổng)
            bytes({0x4C, 0x89, 0xDA});                  // mov rdx, r11 (mô tả = header)
            emit_tag_rdx();                             // rdx = header | gen << 48
            bytes({0x59});                              // pop rcx (bỏ số byte yêu cầu)
            bytes({0xC3});                              // ret: rax = dữ liệu, rdx = header
        } else if (target_ == Target::WindowsX64) {
            // Header từ vùng header (64 MiB, bump 32 byte hoặc danh sách header trống). Dữ liệu: danh sách trống (first-fit, cắt,
            // gộp như Linux), nếu không có thì bump trong vùng dữ liệu 256 MiB cấp một lần bằng VirtualAlloc.
            // Giải phóng: header còn lại với lo = 1 nên con trỏ alias vẫn bị phát hiện.
            bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
            bytes({0x48, 0x81, 0xC6});                  // add rsi, 15
            a_.imm32(15);
            bytes({0x48, 0x81, 0xE6});                  // and rsi, -16 (kích thước dữ liệu)
            a_.imm32(-16);
            int hhave = a_.new_label(), dbump = a_.new_label(), have = a_.new_label(), gotd = a_.new_label();
            int hnew = a_.new_label(), hgot = a_.new_label();
            a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(win_hfree_head_));  // mov rdx, [hfree]
            bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
            a_.jcc(0x84, hnew);                         // jz: không có header trống
            bytes({0x4C, 0x8B, 0x52, 0x10});            // mov r10, [rdx+16] (kế tiếp)
            a_.rip_bss({0x4C, 0x89, 0x15}, static_cast<std::size_t>(win_hfree_head_));  // mov [hfree], r10
            a_.jmp(hgot);
            a_.bind(hnew);
            a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(win_hdr_ptr_));  // mov rdx, [hdr_ptr]
            bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
            a_.jcc(0x85, hhave);                        // jnz: đã có vùng header
            bytes({0x50});                              // push rax (số byte yêu cầu)
            bytes({0x56});                              // push rsi (kích thước dữ liệu)
            bytes({0x48, 0xBE});                        // mov rsi, 64 MiB
            imm64(0x4000000);
            sys_nr(Sys::Mmap);
            sys_insn(Sys::Mmap);                        // VirtualAlloc(0, 64 MiB, RESERVE|COMMIT, RW)
            test_rax();
            a_.jcc(0x84, oom);                          // jz: VirtualAlloc lỗi trả NULL
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(win_hdr_base_));  // mov [hdr_base], rax
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(win_hdr_ptr_));   // mov [hdr_ptr], rax
            bytes({0x48, 0x8D, 0x88});                  // lea rcx, [rax+64 MiB]
            a_.imm32(0x4000000);
            a_.rip_bss({0x48, 0x89, 0x0D}, static_cast<std::size_t>(win_hdr_end_));   // mov [hdr_end], rcx
            bytes({0x5E});                              // pop rsi
            bytes({0x58});                              // pop rax (số byte yêu cầu)
            a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(win_hdr_ptr_));   // mov rdx, [hdr_ptr]
            a_.bind(hhave);
            bytes({0x4C, 0x8D, 0x52, 0x20});            // lea r10, [rdx+32]
            a_.rip_bss({0x4C, 0x3B, 0x15}, static_cast<std::size_t>(win_hdr_end_));   // cmp r10, [hdr_end]
            a_.jcc(0x87, oom);                          // ja: hết vùng header
            a_.rip_bss({0x4C, 0x89, 0x15}, static_cast<std::size_t>(win_hdr_ptr_));   // mov [hdr_ptr], r10
            a_.bind(hgot);
            emit_gen_bump(false);                       // gen của header (tăng khi dùng lại)
            bytes({0x52});                              // push rdx (header, giữ qua phần dữ liệu)
            pool_fit_scan(win_free_head_, dbump, gotd);
            a_.bind(dbump);
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(win_data_ptr_));  // mov rax, [data_ptr]
            bytes({0x48, 0x85, 0xC0});                  // test rax, rax
            a_.jcc(0x85, have);                         // jnz: đã có vùng dữ liệu
            bytes({0x56});                              // push rsi
            bytes({0x48, 0xBE});                        // mov rsi, 256 MiB
            imm64(0x10000000);
            sys_nr(Sys::Mmap);
            sys_insn(Sys::Mmap);                        // VirtualAlloc(0, 256 MiB, RESERVE|COMMIT, RW): vùng dữ liệu
            bytes({0x5E});                              // pop rsi
            test_rax();
            a_.jcc(0x84, oom);
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(win_data_ptr_));  // mov [data_ptr], rax
            bytes({0x48, 0x8D, 0x88});                  // lea rcx, [rax+256 MiB]
            a_.imm32(0x10000000);
            a_.rip_bss({0x48, 0x89, 0x0D}, static_cast<std::size_t>(win_data_end_));  // mov [data_end], rcx
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(win_data_ptr_));  // mov rax, [data_ptr]
            a_.bind(have);
            bytes({0x48, 0x8D, 0x14, 0x30});            // lea rdx, [rax+rsi]
            a_.rip_bss({0x48, 0x3B, 0x15}, static_cast<std::size_t>(win_data_end_));  // cmp rdx, [data_end]
            a_.jcc(0x87, oom);                          // ja: hết vùng dữ liệu
            a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(win_data_ptr_));  // mov [data_ptr], rdx
            a_.bind(gotd);
            bytes({0x5A});                              // pop rdx (header)
            bytes({0x48, 0x89, 0x02});                  // mov [rdx], rax (lo = dữ liệu)
            bytes({0x48, 0x8B, 0x0C, 0x24});            // mov rcx, [rsp] (số byte yêu cầu)
            bytes({0x4C, 0x8D, 0x0C, 0x08});            // lea r9, [rax+rcx]
            bytes({0x4C, 0x89, 0x4A, 0x08});            // mov [rdx+8], r9 (hi)
            bytes({0x4C, 0x8D, 0x4E, 0x20});            // lea r9, [rsi+32]
            bytes({0x4C, 0x89, 0x4A, 0x10});            // mov [rdx+16], r9 (tổng = dữ liệu + 32)
            emit_tag_rdx();                             // rdx = header | gen << 48
            bytes({0x59});                              // pop rcx (bỏ số byte yêu cầu)
            bytes({0xC3});                              // ret: rax = dữ liệu, rdx = header
        } else {
            // Linux: dữ liệu lấy từ danh sách trống (first-fit, cắt phần dư), nếu không có thì bump từ vùng dữ liệu.
            // Header lấy từ danh sách header trống nếu có (gen tăng); con trỏ cũ bị phát hiện qua gen hoặc lo = 1.
            bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
            bytes({0x48, 0x81, 0xC6});                  // add rsi, 15
            a_.imm32(15);
            bytes({0x48, 0x81, 0xE6});                  // and rsi, -16 (kích thước dữ liệu)
            a_.imm32(-16);
            int scan = a_.new_label(), found = a_.new_label(), nosplit = a_.new_label(), link = a_.new_label();
            int sethead = a_.new_label(), take = a_.new_label();
            int bump = a_.new_label(), have = a_.new_label(), hdr = a_.new_label();
            // Khối đầu tiên đủ cỡ (first-fit), dư >= 16 byte thì cắt; cùng logic pool_fit_scan của baremetal/Windows.
            a_.rip_bss({0x4C, 0x8B, 0x05}, static_cast<std::size_t>(linux_free_head_));  // mov r8, [free_head]
            bytes({0x31, 0xFF});                        // xor edi, edi (khối trước)
            a_.bind(scan);
            bytes({0x4D, 0x85, 0xC0});                  // test r8, r8
            a_.jcc(0x84, bump);                         // jz: không có khối đủ cỡ
            bytes({0x49, 0x8B, 0x48, 0x08});            // mov rcx, [r8+8] (kích thước khối)
            bytes({0x48, 0x39, 0xF1});                  // cmp rcx, rsi
            a_.jcc(0x83, found);                        // jae: đủ cỡ
            bytes({0x4C, 0x89, 0xC7});                  // mov rdi, r8
            bytes({0x4D, 0x8B, 0x00});                  // mov r8, [r8] (kế tiếp)
            a_.jmp(scan);
            a_.bind(found);
            bytes({0x49, 0x89, 0xC9});                  // mov r9, rcx
            bytes({0x49, 0x29, 0xF1});                  // sub r9, rsi (phần dư)
            bytes({0x49, 0x83, 0xF9, 0x10});            // cmp r9, 16
            a_.jcc(0x82, nosplit);                      // jb
            bytes({0x4D, 0x8D, 0x14, 0x30});            // lea r10, [r8+rsi] (khối dư)
            bytes({0x49, 0x8B, 0x00});                  // mov rax, [r8] (kế tiếp)
            bytes({0x49, 0x89, 0x02});                  // mov [r10], rax
            bytes({0x4D, 0x89, 0x4A, 0x08});            // mov [r10+8], r9
            bytes({0x4C, 0x89, 0xD0});                  // mov rax, r10
            a_.jmp(link);
            a_.bind(nosplit);
            bytes({0x49, 0x8B, 0x00});                  // mov rax, [r8] (kế tiếp)
            a_.bind(link);
            bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
            a_.jcc(0x84, sethead);
            bytes({0x48, 0x89, 0x07});                  // mov [rdi], rax
            a_.jmp(take);
            a_.bind(sethead);
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(linux_free_head_));  // mov [free_head], rax
            a_.bind(take);
            bytes({0x4C, 0x89, 0xC0});                  // mov rax, r8 (địa chỉ dữ liệu)
            a_.jmp(hdr);
            a_.bind(bump);
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(linux_heap_ptr_));  // mov rax, [ptr]
            bytes({0x48, 0x85, 0xC0});                  // test rax, rax
            a_.jcc(0x85, have);                         // jnz: đã có vùng
            // Lần đầu: vùng dữ liệu 3 GiB và vùng header 1 GiB (NORESERVE).
            bytes({0x56});                              // push rsi
            inl_mmap_anon(0xC0000000, oom);             // vùng dữ liệu 3 GiB
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(linux_heap_ptr_));  // mov [ptr], rax
            bytes({0x48, 0xB9});                        // mov rcx, size
            imm64(0xC0000000);
            bytes({0x48, 0x01, 0xC1});                  // add rcx, rax
            a_.rip_bss({0x48, 0x89, 0x0D}, static_cast<std::size_t>(linux_heap_end_));  // mov [end], rcx
            inl_mmap_anon(0x40000000, oom);             // vùng header 1 GiB
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(linux_hdr_ptr_));   // mov [hdr_ptr], rax
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(linux_hdr_base_));  // mov [hdr_base], rax
            bytes({0x48, 0xB9});                        // mov rcx, size
            imm64(0x40000000);
            bytes({0x48, 0x01, 0xC1});                  // add rcx, rax
            a_.rip_bss({0x48, 0x89, 0x0D}, static_cast<std::size_t>(linux_hdr_end_));   // mov [hdr_end], rcx
            bytes({0x5E});                              // pop rsi
            a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(linux_heap_ptr_));  // mov rax, [ptr]
            a_.bind(have);
            bytes({0x48, 0x8D, 0x14, 0x30});            // lea rdx, [rax+rsi]
            a_.rip_bss({0x48, 0x3B, 0x15}, static_cast<std::size_t>(linux_heap_end_));  // cmp rdx, [end]
            a_.jcc(0x87, oom);                          // ja: hết vùng dữ liệu
            a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(linux_heap_ptr_));  // mov [ptr], rdx
            a_.bind(hdr);
            int hbump = a_.new_label(), hfill = a_.new_label(), gok = a_.new_label();
                a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(linux_hfree_head_));  // mov rdx, [hfree]
                bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
                a_.jcc(0x84, hbump);                        // jz: không có header trống
                bytes({0x4C, 0x8B, 0x52, 0x10});            // mov r10, [rdx+16] (kế tiếp)
                a_.rip_bss({0x4C, 0x89, 0x15}, static_cast<std::size_t>(linux_hfree_head_));  // mov [hfree], r10
                a_.jmp(hfill);
                a_.bind(hbump);
                a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(linux_hdr_ptr_));   // mov rdx, [hdr_ptr]
                bytes({0x4C, 0x8D, 0x52, 0x20});            // lea r10, [rdx+32]
                a_.rip_bss({0x4C, 0x3B, 0x15}, static_cast<std::size_t>(linux_hdr_end_));   // cmp r10, [hdr_end]
                a_.jcc(0x87, oom);                          // ja: hết vùng header
                a_.rip_bss({0x4C, 0x89, 0x15}, static_cast<std::size_t>(linux_hdr_ptr_));   // mov [hdr_ptr], r10
                a_.bind(hfill);
                bytes({0x48, 0x8B, 0x4A, 0x18});            // mov rcx, [rdx+24]  (gen cũ)
                bytes({0x48, 0xFF, 0xC1});                  // inc rcx
                bytes({0x48, 0x81, 0xF9, 0xFF, 0xFF, 0x00, 0x00});  // cmp rcx, 0xFFFF
                a_.jcc(0x86, gok);                          // jbe
                bytes({0xB9, 0x01, 0x00, 0x00, 0x00});      // mov ecx, 1 (vòng lại)
                a_.bind(gok);
                bytes({0x48, 0x89, 0x4A, 0x18});            // mov [rdx+24], rcx  (gen mới)
            bytes({0x48, 0x89, 0x02});                  // mov [rdx], rax        (lo = dữ liệu)
            bytes({0x48, 0x8B, 0x0C, 0x24});            // mov rcx, [rsp]        (số byte yêu cầu)
            bytes({0x4C, 0x8D, 0x0C, 0x08});            // lea r9, [rax+rcx]
            bytes({0x4C, 0x89, 0x4A, 0x08});            // mov [rdx+8], r9       (hi)
            bytes({0x4C, 0x8D, 0x4E, 0x20});            // lea r9, [rsi+32]
            bytes({0x4C, 0x89, 0x4A, 0x10});            // mov [rdx+16], r9      (tổng = dữ liệu + 32)
            bytes({0x48, 0x8B, 0x4A, 0x18});            // mov rcx, [rdx+24]
            bytes({0x48, 0xC1, 0xE1, 0x30});            // shl rcx, 48
            bytes({0x48, 0x09, 0xCA});                  // or rdx, rcx (rdx = header | gen << 48)
            bytes({0x59});                              // pop rcx (bỏ số byte yêu cầu)
            bytes({0xC3});                              // ret: rax = dữ liệu, rdx = header
        }
        bytes({0x59});                              // pop rcx (số byte yêu cầu)
        bytes({0x4C, 0x8D, 0x48, 0x20});            // lea r9, [rax+32]
        bytes({0x4C, 0x89, 0x08});                  // mov [rax], r9        (lo)
        bytes({0x49, 0x01, 0xC9});                  // add r9, rcx
        bytes({0x4C, 0x89, 0x48, 0x08});            // mov [rax+8], r9      (hi)
        bytes({0x48, 0x89, 0x70, 0x10});            // mov [rax+16], rsi    (tổng kích thước)
        a_.rip_bss({0x48, 0x8B, 0x15}, kHeapHead);  // mov rdx, [heap_head]
        bytes({0x48, 0x89, 0x50, 0x18});            // mov [rax+24], rdx    (kế tiếp)
        a_.rip_bss({0x48, 0x89, 0x05}, kHeapHead);  // mov [heap_head], rax
        bytes({0x48, 0x89, 0xC2});                  // mov rdx, rax         (mô tả = header)
        bytes({0x48, 0x83, 0xC0, 0x20});            // add rax, 32          (địa chỉ người dùng)
        bytes({0xC3});
        a_.bind(bad);
        die_with("runtime error: bare_genesis size must be positive");
        a_.bind(oom);
        die_with("runtime error: bare_genesis out of memory");
    }

    // primordial_release: vào rax = địa chỉ người dùng, rdx = header (mô tả) từ bare_genesis. rax = 0 thì bỏ qua.
    // Header phải là khối còn sống trong danh sách và lo của nó phải bằng rax; ngược lại báo lỗi
    // (double free, con trỏ stack, con trỏ phần tử, ...).
    void emit_raw_free() {
        a_.bind(L_raw_free_);
        int ret = a_.new_label();
        int bad = a_.new_label();
        int loop = a_.new_label();
        int found = a_.new_label();
        int mid = a_.new_label();
        int unmap = a_.new_label();
        test_rax();
        a_.jcc(0x84, ret);                          // jz
        if (target_ == Target::LinuxX64) {
            // Linux: header nằm trong vùng header. Kiểm tra header hợp lệ, gen khớp và còn sống
            // (lo == địa chỉ), đánh dấu đã giải phóng (lo = 1, hi = 0) rồi đưa khối dữ liệu vào danh sách trống.
            bytes({0x49, 0x89, 0xD0});              // mov r8, rdx
            bytes({0x49, 0xC1, 0xE0, 0x10});        // shl r8, 16
            bytes({0x49, 0xC1, 0xE8, 0x10});        // shr r8, 16 (r8 = header)
            a_.rip_bss({0x4C, 0x3B, 0x05}, static_cast<std::size_t>(linux_hdr_base_));  // cmp r8, [hdr_base]
            a_.jcc(0x82, bad);                      // jb
            a_.rip_bss({0x4C, 0x3B, 0x05}, static_cast<std::size_t>(linux_hdr_ptr_));   // cmp r8, [hdr_ptr]
            a_.jcc(0x83, bad);                      // jae
            bytes({0x49, 0x89, 0xD1});              // mov r9, rdx
            bytes({0x49, 0xC1, 0xE9, 0x30});        // shr r9, 48 (gen)
            bytes({0x4D, 0x3B, 0x48, 0x18});        // cmp r9, [r8+24]
            a_.jcc(0x85, bad);                      // jne: gen khác (header đã cấp lại)
            bytes({0x49, 0x3B, 0x00});              // cmp rax, [r8] (đã giải phóng thì lo = 1 ≠ rax)
            a_.jcc(0x85, bad);                      // jne
            bytes({0x49, 0xC7, 0x00});              // mov qword [r8], 1
            a_.imm32(1);
            bytes({0x49, 0xC7, 0x40, 0x08});        // mov qword [r8+8], 0
            a_.imm32(0);
            // Trả các trang trọn vẹn của khối về hệ điều hành: madvise(align_up(A+16), align_down(A+S) - start, MADV_DONTNEED).
            // 16 byte đầu của khối (nút danh sách trống) không bị đụng tới. Địa chỉ không đổi; đọc lại trang sẽ là 0.
            int dec_skip = a_.new_label();
            bytes({0x50});                              // push rax (địa chỉ A)
            bytes({0x52});                              // push rdx (header)
            bytes({0x49, 0x8B, 0x70, 0x10});            // mov rsi, [r8+16] (tổng)
            bytes({0x48, 0x83, 0xEE, 0x20});            // sub rsi, 32 (S)
            bytes({0x48, 0x01, 0xC6});                  // add rsi, rax (A+S)
            bytes({0x48, 0x81, 0xE6, 0x00, 0xF0, 0xFF, 0xFF});  // and rsi, -4096 (kết thúc)
            bytes({0x48, 0x8D, 0xB8});                  // lea rdi, [rax+disp32] (A+16+4095)
            a_.imm32(4111);                             // 16 + 4095
            bytes({0x48, 0x81, 0xE7, 0x00, 0xF0, 0xFF, 0xFF});  // and rdi, -4096 (bắt đầu)
            bytes({0x48, 0x39, 0xFE});                  // cmp rsi, rdi
            a_.jcc(0x86, dec_skip);                     // jbe: không có trang trọn vẹn
            bytes({0x48, 0x29, 0xFE});                  // sub rsi, rdi (độ dài)
            bytes({0xBA});                              // mov edx, 4 (MADV_DONTNEED)
            a_.imm32(4);
            bytes({0xB8});                              // mov eax, 28 (SYS_madvise)
            a_.imm32(28);
            sys_insn(Sys::Madvise);
            a_.bind(dec_skip);
            bytes({0x5A});                              // pop rdx
            bytes({0x58});                              // pop rax
            // Gộp theo thứ tự địa chỉ (cùng logic pool_coalesce của baremetal/Windows).
            int walk = a_.new_label(), atend = a_.new_label(), insert = a_.new_label(), sethead = a_.new_label();
            int mergecur = a_.new_label(), fin = a_.new_label();
            bytes({0x4D, 0x8B, 0x48, 0x10});            // mov r9, [r8+16] (tổng)
            bytes({0x49, 0x83, 0xE9, 0x20});            // sub r9, 32 (kích thước dữ liệu S)
            a_.rip_bss({0x4C, 0x8B, 0x15}, static_cast<std::size_t>(linux_hfree_head_));  // mov r10, [hfree]
            bytes({0x4D, 0x89, 0x50, 0x10});            // mov [r8+16], r10 (liên kết header vào danh sách trống)
            a_.rip_bss({0x4C, 0x89, 0x05}, static_cast<std::size_t>(linux_hfree_head_));  // mov [hfree], r8
            a_.rip_bss({0x4C, 0x8B, 0x05}, static_cast<std::size_t>(linux_free_head_));  // mov r8, [free_head]
            bytes({0x31, 0xFF});                        // xor edi, edi (khối trước)
            a_.bind(walk);
            bytes({0x4D, 0x85, 0xC0});                  // test r8, r8
            a_.jcc(0x84, atend);                        // jz
            bytes({0x49, 0x39, 0xC0});                  // cmp r8, rax
            a_.jcc(0x83, atend);                        // jae: khối này có địa chỉ >= A
            bytes({0x4C, 0x89, 0xC7});                  // mov rdi, r8
            bytes({0x4D, 0x8B, 0x00});                  // mov r8, [r8]
            a_.jmp(walk);
            a_.bind(atend);
            bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
            a_.jcc(0x84, insert);                       // jz: không có khối trước
            bytes({0x49, 0x89, 0xFA});                  // mov r10, rdi
            bytes({0x4C, 0x03, 0x57, 0x08});            // add r10, [rdi+8] (cuối khối trước)
            bytes({0x49, 0x39, 0xC2});                  // cmp r10, rax
            a_.jcc(0x85, insert);                       // jne: không kề
            bytes({0x4C, 0x01, 0x4F, 0x08});            // add [rdi+8], r9 (gộp A vào khối trước)
            bytes({0x4E, 0x8D, 0x14, 0x08});            // lea r10, [rax+r9]
            bytes({0x4D, 0x39, 0xC2});                  // cmp r10, r8
            a_.jcc(0x85, fin);                          // jne
            bytes({0x4D, 0x8B, 0x50, 0x08});            // mov r10, [r8+8]
            bytes({0x4C, 0x01, 0x57, 0x08});            // add [rdi+8], r10 (gộp khối sau)
            bytes({0x4D, 0x8B, 0x10});                  // mov r10, [r8]
            bytes({0x4C, 0x89, 0x17});                  // mov [rdi], r10
            a_.jmp(fin);
            a_.bind(insert);
            bytes({0x4C, 0x89, 0x48, 0x08});            // mov [rax+8], r9 (kích thước)
            bytes({0x4C, 0x89, 0x00});                  // mov [rax], r8 (kế tiếp)
            bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
            a_.jcc(0x84, sethead);                      // jz
            bytes({0x48, 0x89, 0x07});                  // mov [rdi], rax
            a_.jmp(mergecur);
            a_.bind(sethead);
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(linux_free_head_));  // mov [free_head], rax
            a_.bind(mergecur);
            bytes({0x4E, 0x8D, 0x14, 0x08});            // lea r10, [rax+r9]
            bytes({0x4D, 0x39, 0xC2});                  // cmp r10, r8
            a_.jcc(0x85, fin);                          // jne
            bytes({0x4D, 0x8B, 0x50, 0x08});            // mov r10, [r8+8]
            bytes({0x4C, 0x01, 0x50, 0x08});            // add [rax+8], r10 (gộp khối sau vào A)
            bytes({0x4D, 0x8B, 0x10});                  // mov r10, [r8]
            bytes({0x4C, 0x89, 0x10});                  // mov [rax], r10
            a_.bind(fin);
            a_.jmp(ret);
        } else if (target_ == Target::BareMetalX64) {
            // Header nằm trong vùng header: H (bỏ gen) phải nằm trong [heap_base, hdr_ptr), gen khớp và lo == rax.
            // Đánh dấu header đã giải phóng (lo = 1, hi = 0); phần dữ liệu (tổng - 32) vào free list.
            emit_hdr_mask();                            // r8 = header
            a_.rip_bss({0x48, 0x8D, 0x0D}, static_cast<std::size_t>(bare_heap_base_));  // lea rcx, [heap_base]
            bytes({0x49, 0x39, 0xC8});                  // cmp r8, rcx
            a_.jcc(0x82, bad);                          // jb: header ngoài heap (con trỏ stack, ...)
            a_.rip_bss({0x4C, 0x3B, 0x05}, static_cast<std::size_t>(bare_hdr_ptr_));   // cmp r8, [hdr_ptr]
            a_.jcc(0x83, bad);                          // jae: header chưa cấp
            emit_gen_match(bad);                        // gen khớp (không thì header đã cấp lại)
            bytes({0x49, 0x3B, 0x00});                  // cmp rax, [r8] (đã giải phóng thì lo = 1 ≠ rax)
            a_.jcc(0x85, bad);                          // jne
            bytes({0x49, 0xC7, 0x00});                  // mov qword [r8], 1
            a_.imm32(1);
            bytes({0x49, 0xC7, 0x40, 0x08});            // mov qword [r8+8], 0
            a_.imm32(0);
            pool_coalesce(bare_free_head_, bare_hfree_head_);
            a_.jmp(ret);
        } else if (target_ == Target::WindowsX64) {
            // Header phải nằm trong vùng header (rdx trong [hdr_base, hdr_ptr)) và lo == rax; đánh dấu đã giải phóng
            // (lo = 1, hi = 0), rồi gộp khối dữ liệu vào danh sách trống (vùng dữ liệu được dùng lại, không VirtualFree).
            emit_hdr_mask();                            // r8 = header
            a_.rip_bss({0x4C, 0x3B, 0x05}, static_cast<std::size_t>(win_hdr_base_));  // cmp r8, [hdr_base]
            a_.jcc(0x82, bad);                          // jb
            a_.rip_bss({0x4C, 0x3B, 0x05}, static_cast<std::size_t>(win_hdr_ptr_));   // cmp r8, [hdr_ptr]
            a_.jcc(0x83, bad);                          // jae
            emit_gen_match(bad);                        // gen khớp (không thì header đã cấp lại)
            bytes({0x49, 0x3B, 0x00});                  // cmp rax, [r8] (đã giải phóng thì lo = 1 ≠ rax)
            a_.jcc(0x85, bad);                          // jne
            bytes({0x49, 0xC7, 0x00});                  // mov qword [r8], 1
            a_.imm32(1);
            bytes({0x49, 0xC7, 0x40, 0x08});            // mov qword [r8+8], 0
            a_.imm32(0);
            // Trả các trang trọn vẹn về hệ điều hành (MEM_RESET), như Linux; 16 byte đầu của khối giữ nguyên.
            int dec_skip_w = a_.new_label();
            bytes({0x50});                              // push rax (địa chỉ A; win routine giữ rdx, r8)
            bytes({0x49, 0x8B, 0x70, 0x10});            // mov rsi, [r8+16] (tổng)
            bytes({0x48, 0x83, 0xEE, 0x20});            // sub rsi, 32 (S)
            bytes({0x48, 0x01, 0xC6});                  // add rsi, rax (A+S)
            bytes({0x48, 0x81, 0xE6, 0x00, 0xF0, 0xFF, 0xFF});  // and rsi, -4096 (kết thúc)
            bytes({0x48, 0x8D, 0xB8});                  // lea rdi, [rax+disp32] (A+16+4095)
            a_.imm32(4111);                             // 16 + 4095
            bytes({0x48, 0x81, 0xE7, 0x00, 0xF0, 0xFF, 0xFF});  // and rdi, -4096 (bắt đầu)
            bytes({0x48, 0x39, 0xFE});                  // cmp rsi, rdi
            a_.jcc(0x86, dec_skip_w);                   // jbe: không có trang trọn vẹn
            bytes({0x48, 0x29, 0xFE});                  // sub rsi, rdi (độ dài)
            bytes({0xBA});                              // mov edx, 4 (advice, win routine bỏ qua)
            a_.imm32(4);
            sys_insn(Sys::Madvise);
            a_.bind(dec_skip_w);
            bytes({0x58});                              // pop rax
            pool_coalesce(win_free_head_, win_hfree_head_);
            a_.jmp(ret);
        }
        a_.bind(ret);
        bytes({0xC3});
        a_.bind(bad);
        die_with("runtime error: primordial_release of a pointer that is not a live heap block (double free?)");
    }

    // Nối chuỗi. Vào: rsi/r8 = (địa chỉ, độ dài) vế trái; rdi/r9 = vế phải.
    // Ra: rax = địa chỉ mới, rdx = độ dài. Chuỗi mới cấp bằng bare_genesis (không giải phóng tự động).
    void emit_str_concat() {
        a_.bind(L_str_concat_);
        bytes({0x56});                      // push rsi
        bytes({0x41, 0x50});                // push r8
        bytes({0x57});                      // push rdi
        bytes({0x41, 0x51});                // push r9
        bytes({0x4B, 0x8D, 0x04, 0x08});    // lea rax, [r8+r9]
        bytes({0x48, 0x85, 0xC0});          // test rax, rax
        int ok = a_.new_label();
        a_.jcc(0x85, ok);                   // jnz
        bytes({0xB8, 0x01, 0x00, 0x00, 0x00});  // mov eax, 1 (chuỗi rỗng vẫn cấp 1 byte)
        a_.bind(ok);
        a_.call(L_raw_alloc_);              // rax = địa chỉ đích
        bytes({0x41, 0x59});                // pop r9
        bytes({0x5F});                      // pop rdi
        bytes({0x41, 0x58});                // pop r8
        bytes({0x5E});                      // pop rsi
        bytes({0x49, 0x89, 0xC2});          // mov r10, rax   (đích)
        bytes({0x49, 0x89, 0xFB});          // mov r11, rdi   (địa chỉ vế phải)
        bytes({0x4C, 0x89, 0xD7});          // mov rdi, r10
        bytes({0x4C, 0x89, 0xC1});          // mov rcx, r8
        bytes({0xF3, 0xA4});                // rep movsb (vế trái)
        bytes({0x4C, 0x89, 0xDE});          // mov rsi, r11
        bytes({0x4C, 0x89, 0xC9});          // mov rcx, r9
        bytes({0xF3, 0xA4});                // rep movsb (vế phải)
        bytes({0x4C, 0x89, 0xD0});          // mov rax, r10
        bytes({0x4B, 0x8D, 0x14, 0x08});    // lea rdx, [r8+r9]
        bytes({0xC3});                      // ret
    }

    void emit_cstr() {
        a_.bind(L_cstr_);
        bytes({0x56, 0x51});                    // push rsi; push rcx
        bytes({0x48, 0x8D, 0x41, 0x01});        // lea rax, [rcx+1]
        a_.call(L_raw_alloc_);
        bytes({0x59, 0x5E});                    // pop rcx; pop rsi
        bytes({0x50});                          // push rax (buf)
        bytes({0x48, 0x89, 0xC7});              // mov rdi, rax
        bytes({0xF3, 0xA4});                    // rep movsb
        bytes({0xC6, 0x07, 0x00});              // mov byte [rdi], 0
        bytes({0x58});                          // pop rax
        bytes({0xC3});
    }

    // Routine: pack mảng i32 -> byte. Vào rsi = base, rcx = len. Ra rax = buf, rdx = 1 nếu đủ 0..255.
    void emit_pack() {
        a_.bind(L_pack_);
        int loop = a_.new_label(), ok = a_.new_label(), bad = a_.new_label();
        bytes({0x56, 0x51});                    // push rsi; push rcx
        bytes({0x48, 0x8D, 0x41, 0x01});        // lea rax, [rcx+1]
        a_.call(L_raw_alloc_);
        bytes({0x59, 0x5E});                    // pop rcx; pop rsi
        bytes({0x45, 0x31, 0xC0});              // xor r8d, r8d
        a_.bind(loop);
        bytes({0x49, 0x39, 0xC8});              // cmp r8, rcx
        a_.jcc(0x83, ok);                       // jae
        bytes({0x46, 0x8B, 0x0C, 0x86});        // mov r9d, [rsi+r8*4]
        bytes({0x41, 0x81, 0xF9, 0xFF, 0x00, 0x00, 0x00});  // cmp r9d, 255
        a_.jcc(0x87, bad);                      // ja: âm hoặc > 255 (không dấu)
        bytes({0x46, 0x88, 0x0C, 0x00});        // mov [rax+r8], r9b
        bytes({0x49, 0xFF, 0xC0});              // inc r8
        a_.jmp(loop);
        a_.bind(ok);
        bytes({0xBA, 0x01, 0x00, 0x00, 0x00});  // mov edx, 1
        bytes({0xC3});
        a_.bind(bad);
        bytes({0x31, 0xD2});                    // xor edx, edx
        bytes({0xC3});
    }

    // Routine: revelation<->receive_line. Đọc từng byte từ stdin (fd 0) cho tới '\n' hoặc EOF.
    // Giống std::getline của VM: bỏ '\n', giữ '\r', EOF không có dữ liệu thì trả chuỗi rỗng.
    // Ra: rax = địa chỉ, rdx = độ dài. Khung 48 byte: [0]=bộ đệm, [8]=độ dài, [16]=sức chứa,
    // [24]=byte vừa đọc, [32]=bộ đệm mới khi mở rộng. Mở rộng gấp đôi bằng bare_genesis + rep movsb.
    void emit_read_line() {
        a_.bind(L_read_line_);
        int loop = a_.new_label(), eol = a_.new_label(), store = a_.new_label();
        bytes({0x48, 0x83, 0xEC, 0x30});        // sub rsp, 48
        bytes({0x48, 0xC7, 0x44, 0x24, 0x10});  // mov qword [rsp+16], 128 (sức chứa ban đầu)
        a_.imm32(128);
        bytes({0xB8});                          // mov eax, 128
        a_.imm32(128);
        a_.call(L_raw_alloc_);                  // rax = bộ đệm
        bytes({0x48, 0x89, 0x04, 0x24});        // mov [rsp], rax
        bytes({0x48, 0xC7, 0x44, 0x24, 0x08});  // mov qword [rsp+8], 0 (độ dài)
        a_.imm32(0);
        a_.bind(loop);
        bytes({0x31, 0xFF});                    // xor edi, edi        (fd 0)
        bytes({0x48, 0x8D, 0x74, 0x24, 0x18});  // lea rsi, [rsp+24]
        bytes({0xBA, 0x01, 0x00, 0x00, 0x00});  // mov edx, 1
        sys_nr(Sys::Read);                    // xor eax, eax        (read)
        sys_insn(Sys::Read);                    // syscall
        bytes({0x48, 0x85, 0xC0});              // test rax, rax
        a_.jcc(0x8E, eol);                      // jle: EOF hoặc lỗi
        bytes({0x80, 0x7C, 0x24, 0x18, 0x0A});  // cmp byte [rsp+24], 10
        a_.jcc(0x84, eol);                      // je: '\n'
        if (target_ == Target::WindowsX64) {    // text mode: bỏ '\r' của CRLF (console, tệp Windows)
            bytes({0x80, 0x7C, 0x24, 0x18, 0x0D});  // cmp byte [rsp+24], 13
            a_.jcc(0x84, loop);                 // je: đọc ký tự tiếp theo
        }
        bytes({0x48, 0x8B, 0x54, 0x24, 0x08});  // mov rdx, [rsp+8]    (độ dài)
        bytes({0x48, 0x3B, 0x54, 0x24, 0x10});  // cmp rdx, [rsp+16]   (sức chứa)
        a_.jcc(0x82, store);                    // jb: còn chỗ
        bytes({0x48, 0x8B, 0x44, 0x24, 0x10});  // mov rax, [rsp+16]
        bytes({0x48, 0x01, 0xC0});              // add rax, rax        (gấp đôi)
        bytes({0x48, 0x89, 0x44, 0x24, 0x10});  // mov [rsp+16], rax
        a_.call(L_raw_alloc_);                  // rax = bộ đệm mới
        bytes({0x48, 0x89, 0x44, 0x24, 0x20});  // mov [rsp+32], rax
        bytes({0x48, 0x89, 0xC7});              // mov rdi, rax
        bytes({0x48, 0x8B, 0x34, 0x24});        // mov rsi, [rsp]      (bộ đệm cũ)
        bytes({0x48, 0x8B, 0x4C, 0x24, 0x08});  // mov rcx, [rsp+8]    (độ dài cũ)
        bytes({0xF3, 0xA4});                    // rep movsb
        bytes({0x48, 0x8B, 0x44, 0x24, 0x20});  // mov rax, [rsp+32]
        bytes({0x48, 0x89, 0x04, 0x24});        // mov [rsp], rax
        a_.bind(store);
        bytes({0x48, 0x8B, 0x54, 0x24, 0x08});  // mov rdx, [rsp+8]    (vị trí ghi)
        bytes({0x48, 0x8B, 0x04, 0x24});        // mov rax, [rsp]
        bytes({0x8A, 0x4C, 0x24, 0x18});        // mov cl, [rsp+24]
        bytes({0x88, 0x0C, 0x10});              // mov [rax+rdx], cl
        bytes({0x48, 0xFF, 0x44, 0x24, 0x08});  // inc qword [rsp+8]
        a_.jmp(loop);
        a_.bind(eol);
        bytes({0x48, 0x8B, 0x04, 0x24});        // mov rax, [rsp]
        bytes({0x48, 0x8B, 0x54, 0x24, 0x08});  // mov rdx, [rsp+8]
        bytes({0x48, 0x83, 0xC4, 0x30});        // add rsp, 48
        bytes({0xC3});                          // ret
    }

    // Routine: ghi đủ dữ liệu. Vào r8 = fd, r9 = độ dài còn lại, r10 = con trỏ. Ra rax = 1 hoặc 0.
    void emit_write_all() {
        a_.bind(L_write_all_);
        int loop = a_.new_label(), ok = a_.new_label(), bad = a_.new_label();
        a_.bind(loop);
        bytes({0x4D, 0x85, 0xC9});              // test r9, r9
        a_.jcc(0x84, ok);                       // jz
        bytes({0x4C, 0x89, 0xC7});              // mov rdi, r8
        bytes({0x4C, 0x89, 0xD6});              // mov rsi, r10
        bytes({0x4C, 0x89, 0xCA});              // mov rdx, r9
        sys_nr(Sys::Write);  // mov eax, 1 (write)
        sys_insn(Sys::Write);
        bytes({0x48, 0x85, 0xC0});              // test rax, rax
        a_.jcc(0x8E, bad);                      // jle
        bytes({0x49, 0x01, 0xC2});              // add r10, rax
        bytes({0x49, 0x29, 0xC1});              // sub r9, rax
        a_.jmp(loop);
        a_.bind(ok);
        bytes({0xB8, 0x01, 0x00, 0x00, 0x00});  // mov eax, 1
        bytes({0xC3});
        a_.bind(bad);
        bytes({0x31, 0xC0});                    // xor eax, eax
        bytes({0xC3});
    }

    // index_of: thử từng vị trí i, so sánh mẫu byte theo byte. r10 = i, rdx = j.
    void emit_str_index() {
        a_.bind(L_str_index_);
        int outer = a_.new_label();
        int inner = a_.new_label();
        int next = a_.new_label();
        int found = a_.new_label();
        int notfound = a_.new_label();
        bytes({0x45, 0x31, 0xD2});              // xor r10d, r10d (i = 0)
        a_.bind(outer);
        bytes({0x4B, 0x8D, 0x04, 0x0A});        // lea rax, [r10+r9]   (i + độ dài mẫu)
        bytes({0x4C, 0x39, 0xC0});              // cmp rax, r8
        a_.jcc(0x87, notfound);                 // ja: vượt quá chuỗi
        bytes({0x31, 0xD2});                    // xor edx, edx (j = 0)
        a_.bind(inner);
        bytes({0x4C, 0x39, 0xCA});              // cmp rdx, r9
        a_.jcc(0x83, found);                    // jae: đã khớp hết mẫu
        bytes({0x49, 0x8D, 0x04, 0x12});        // lea rax, [r10+rdx]
        bytes({0x0F, 0xB6, 0x04, 0x06});        // movzx eax, byte [rsi+rax]
        bytes({0x0F, 0xB6, 0x0C, 0x17});        // movzx ecx, byte [rdi+rdx]
        bytes({0x39, 0xC8});                    // cmp eax, ecx
        a_.jcc(0x85, next);                     // jne
        bytes({0x48, 0xFF, 0xC2});              // inc rdx
        a_.jmp(inner);
        a_.bind(next);
        bytes({0x49, 0xFF, 0xC2});              // inc r10
        a_.jmp(outer);
        a_.bind(found);
        bytes({0x4C, 0x89, 0xD0});              // mov rax, r10
        bytes({0xC3});                          // ret
        a_.bind(notfound);
        bytes({0x48, 0xC7, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF});  // mov rax, -1
        bytes({0xC3});                          // ret
    }

    // Số nguyên 64-bit -> chuỗi thập phân. Vào: rax = giá trị. Ra: rax = địa chỉ, rdx = độ dài.
    // Bộ đệm 32 byte cấp bằng bare_genesis; ghi từ cuối lên.
    void emit_int_to_str() {
        a_.bind(L_int_to_str_);
        bytes({0x50});                              // push rax (giá trị)
        bytes({0xB8, 0x20, 0x00, 0x00, 0x00});      // mov eax, 32
        a_.call(L_raw_alloc_);                      // rax = bộ đệm
        bytes({0x49, 0x89, 0xC3});                  // mov r11, rax (gốc bộ đệm)
        bytes({0x59});                              // pop rcx (giá trị)
        bytes({0x45, 0x31, 0xC9});                  // xor r9d, r9d (cờ âm)
        bytes({0x48, 0x85, 0xC9});                  // test rcx, rcx
        int pos = a_.new_label();
        a_.jcc(0x89, pos);                          // jns
        bytes({0x48, 0xF7, 0xD9});                  // neg rcx
        bytes({0x41, 0xB9, 0x01, 0x00, 0x00, 0x00});  // mov r9d, 1
        a_.bind(pos);
        bytes({0x4D, 0x8D, 0x43, 0x20});            // lea r8, [r11+32] (cuối bộ đệm)
        bytes({0x41, 0xBA, 0x0A, 0x00, 0x00, 0x00}); // mov r10d, 10
        int digit = a_.new_label();
        a_.bind(digit);
        bytes({0x48, 0x89, 0xC8});                  // mov rax, rcx
        bytes({0x31, 0xD2});                        // xor edx, edx
        bytes({0x49, 0xF7, 0xF2});                  // div r10 (rax = thương, rdx = số dư)
        bytes({0x49, 0xFF, 0xC8});                  // dec r8
        bytes({0x80, 0xC2, 0x30});                  // add dl, '0'
        bytes({0x41, 0x88, 0x10});                  // mov [r8], dl
        bytes({0x48, 0x89, 0xC1});                  // mov rcx, rax
        bytes({0x48, 0x85, 0xC9});                  // test rcx, rcx
        a_.jcc(0x85, digit);                        // jnz
        bytes({0x4D, 0x85, 0xC9});                  // test r9, r9
        int nosign = a_.new_label();
        a_.jcc(0x84, nosign);                       // jz
        bytes({0x49, 0xFF, 0xC8});                  // dec r8
        bytes({0x41, 0xC6, 0x00, 0x2D});            // mov byte [r8], '-'
        a_.bind(nosign);
        bytes({0x4C, 0x89, 0xC0});                  // mov rax, r8
        bytes({0x4C, 0x89, 0xDA});                  // mov rdx, r11
        bytes({0x48, 0x83, 0xC2, 0x20});            // add rdx, 32
        bytes({0x48, 0x29, 0xC2});                  // sub rdx, rax  (độ dài)
        bytes({0xC3});                              // ret
    }

    // chain<->rune_from(c): chuỗi một byte có mã là 8 bit thấp của c (ngoài 0..255 lấy modulo 256).
    void emit_char_from() {
        a_.bind(L_char_from_);
        bytes({0x50});                              // push rax (mã)
        bytes({0xB8, 0x01, 0x00, 0x00, 0x00});      // mov eax, 1
        a_.call(L_raw_alloc_);                      // rax = bộ đệm 1 byte
        bytes({0x59});                              // pop rcx (mã)
        bytes({0x88, 0x08});                        // mov [rax], cl
        bytes({0xBA, 0x01, 0x00, 0x00, 0x00});      // mov edx, 1 (độ dài)
        bytes({0xC3});                              // ret
    }

    // Routine thay syscall trên baremetal-x64 (chỉ dùng khi target là baremetal).
    // Quy ước như syscall Linux: rsi/rdx là địa chỉ và độ dài; mọi thanh ghi khác được giữ nguyên.
    // Dùng cổng serial COM1: 0x3F8 là dữ liệu, 0x3FD là trạng thái (bit 0 có dữ liệu, bit 5 bộ đệm phát trống).
    void emit_bare_io() {
        // write: ra rax = độ dài.
        a_.bind(a_.bare_write_);
        {
            int loop = a_.new_label(), wait = a_.new_label(), done = a_.new_label();
            bytes({0x52, 0x56, 0x57});                  // push rdx; push rsi; push rdi
            bytes({0x48, 0x89, 0xD1});                  // mov rcx, rdx
            a_.bind(loop);
            bytes({0x48, 0x85, 0xC9});                  // test rcx, rcx
            a_.jcc(0x84, done);
            a_.bind(wait);
            bytes({0x66, 0xBA, 0xFD, 0x03});            // mov dx, 0x3FD
            bytes({0xEC});                              // in al, dx
            bytes({0xA8, 0x20});                        // test al, 0x20 (bộ đệm phát trống)
            a_.jcc(0x84, wait);
            bytes({0x66, 0xBA, 0xF8, 0x03});            // mov dx, 0x3F8
            bytes({0x8A, 0x06});                        // mov al, [rsi]
            bytes({0xEE});                              // out dx, al
            bytes({0x48, 0xFF, 0xC6});                  // inc rsi
            bytes({0x48, 0xFF, 0xC9});                  // dec rcx
            a_.jmp(loop);
            a_.bind(done);
            bytes({0x48, 0x8B, 0x44, 0x24, 0x10});      // mov rax, [rsp+16] (độ dài ban đầu)
            bytes({0x5F, 0x5E, 0x5A});                  // pop rdi; pop rsi; pop rdx
            bytes({0xC3});
        }
        // read: đọc đến khi gặp '\n', Ctrl-D (EOF) hoặc đủ rdx byte. Ra rax = số byte đã đọc.
        a_.bind(a_.bare_read_);
        {
            int loop = a_.new_label(), wait = a_.new_label(), done = a_.new_label();
            bytes({0x52, 0x56, 0x57});                  // push rdx; push rsi; push rdi
            bytes({0x48, 0x89, 0xD1});                  // mov rcx, rdx
            a_.bind(loop);
            bytes({0x48, 0x85, 0xC9});                  // test rcx, rcx
            a_.jcc(0x84, done);
            a_.bind(wait);
            bytes({0x66, 0xBA, 0xFD, 0x03});            // mov dx, 0x3FD
            bytes({0xEC});                              // in al, dx
            bytes({0xA8, 0x01});                        // test al, 0x01 (có dữ liệu)
            a_.jcc(0x84, wait);
            bytes({0x66, 0xBA, 0xF8, 0x03});            // mov dx, 0x3F8
            bytes({0xEC});                              // in al, dx
            bytes({0x3C, 0x04});                        // cmp al, 0x04 (Ctrl-D = EOF như tty)
            a_.jcc(0x84, done);                         // je: trả số byte đã đọc, không tính Ctrl-D
            bytes({0x88, 0x06});                        // mov [rsi], al
            bytes({0x48, 0xFF, 0xC6});                  // inc rsi
            bytes({0x48, 0xFF, 0xC9});                  // dec rcx
            bytes({0x3C, 0x0A});                        // cmp al, '\n'
            a_.jcc(0x84, done);
            a_.jmp(loop);
            a_.bind(done);
            bytes({0x48, 0x8B, 0x44, 0x24, 0x10});      // mov rax, [rsp+16] (độ dài ban đầu)
            bytes({0x48, 0x29, 0xC8});                  // sub rax, rcx
            bytes({0x5F, 0x5E, 0x5A});                  // pop rdi; pop rsi; pop rdx
            bytes({0xC3});
        }
        // halt: thoát = dừng CPU (không có OS để trả mã thoát).
        a_.bind(a_.bare_halt_);
        bytes({0xFA, 0xF4, 0xEB, 0xFD});                // cli; hlt; jmp (lặp hlt)
    }

    // Routine Windows (ABI x64) thay syscall. Vào như syscall Linux (rdi, rsi, rdx); ra rax.
    // Khung: lưu rdi, rsi, rdx, r8, r9, r10 (rbp-8 .. rbp-48); căn rsp 16; shadow space 32 byte.
    // [rsp+32..] là tham số thứ 5 trở đi; [rsp+40] là ô cục bộ (số byte, con trỏ kết quả).
    // Khôi phục mọi thanh ghi trên, trừ rax.
    // Slot IAT: 0 GetStdHandle, 1 WriteFile, 2 ReadFile, 3 ExitProcess, 4 VirtualAlloc, 5 VirtualFree,
    //           6 CreateFileA, 7 CloseHandle, 8 SetFilePointerEx.
    void win_prologue(std::uint8_t frame) {
        bytes({0x55, 0x48, 0x89, 0xE5});                // push rbp; mov rbp, rsp
        bytes({0x57, 0x56, 0x52});                      // push rdi; push rsi; push rdx
        bytes({0x41, 0x50, 0x41, 0x51, 0x41, 0x52});    // push r8; push r9; push r10
        bytes({0x48, 0x83, 0xE4, 0xF0});                // and rsp, -16
        bytes({0x48, 0x83, 0xEC, frame});               // sub rsp, frame
    }
    void win_epilogue() {
        bytes({0x48, 0x8D, 0x65, 0xD0});                // lea rsp, [rbp-48]
        bytes({0x41, 0x5A, 0x41, 0x59, 0x41, 0x58});    // pop r10; pop r9; pop r8
        bytes({0x5A, 0x5E, 0x5F, 0x5D, 0xC3});          // pop rdx; pop rsi; pop rdi; pop rbp; ret
    }
    // Gọi ReadFile/WriteFile với (rcx=handle, rdx=buf [rbp-16], r8=len [rbp-24]); số byte ở [rsp+40].
    void win_io_call(std::size_t slot) {
        bytes({0x48, 0x8B, 0x55, 0xF0});                // mov rdx, [rbp-16]  (buf)
        bytes({0x4C, 0x8B, 0x45, 0xE8});                // mov r8, [rbp-24]   (len)
        bytes({0x4C, 0x8D, 0x4C, 0x24, 0x28});          // lea r9, [rsp+40]   (&số byte)
        bytes({0xC7, 0x44, 0x24, 0x28});                // mov dword [rsp+40], 0
        a_.imm32(0);
        bytes({0x48, 0xC7, 0x44, 0x24, 0x20});          // mov qword [rsp+32], 0 (lpOverlapped)
        a_.imm32(0);
        a_.call_iat(slot);
        bytes({0x8B, 0x44, 0x24, 0x28});                // mov eax, [rsp+40]
    }
    void emit_win_io() {
        // write(fd=rdi, buf=rsi, len=rdx): fd 1 -> STD_OUTPUT, fd 2 -> STD_ERROR, khác -> HANDLE tệp.
        a_.bind(a_.win_write_);
        {
            int notout = a_.new_label(), handle = a_.new_label(), getstd = a_.new_label(), have = a_.new_label();
            win_prologue(48);
            bytes({0x48, 0x8B, 0x45, 0xF8});            // mov rax, [rbp-8]   (fd)
            bytes({0x48, 0x83, 0xF8, 0x01});            // cmp rax, 1
            a_.jcc(0x85, notout);                       // jne
            bytes({0xB9});                              // mov ecx, -11 (STD_OUTPUT_HANDLE)
            a_.imm32(-11);
            a_.jmp(getstd);
            a_.bind(notout);
            bytes({0x48, 0x83, 0xF8, 0x02});            // cmp rax, 2
            a_.jcc(0x85, handle);                       // jne
            bytes({0xB9});                              // mov ecx, -12 (STD_ERROR_HANDLE)
            a_.imm32(-12);
            a_.jmp(getstd);
            a_.bind(handle);
            bytes({0x48, 0x89, 0xC1});                  // mov rcx, rax (HANDLE tệp)
            a_.jmp(have);
            a_.bind(getstd);
            a_.call_iat(0);                             // rax = GetStdHandle(rcx)
            bytes({0x48, 0x89, 0xC1});                  // mov rcx, rax
            a_.bind(have);
            win_io_call(1);                             // WriteFile
            win_epilogue();
        }
        // read(fd=rdi, buf=rsi, len=rdx): fd 0 -> STD_INPUT, khác -> HANDLE tệp. Ra số byte đọc (0 khi EOF).
        a_.bind(a_.win_read_);
        {
            int handle = a_.new_label(), have = a_.new_label();
            win_prologue(48);
            bytes({0x48, 0x8B, 0x4D, 0xF8});            // mov rcx, [rbp-8]   (fd)
            bytes({0x48, 0x85, 0xC9});                  // test rcx, rcx
            a_.jcc(0x85, handle);                       // jnz: HANDLE tệp
            bytes({0xB9});                              // mov ecx, -10 (STD_INPUT_HANDLE)
            a_.imm32(-10);
            a_.call_iat(0);                             // GetStdHandle
            bytes({0x48, 0x89, 0xC1});                  // mov rcx, rax
            a_.jmp(have);
            a_.bind(handle);                            // rcx = fd (HANDLE)
            a_.bind(have);
            win_io_call(2);                             // ReadFile
            win_epilogue();
        }
        // exit(code=rdi): ExitProcess, không trở về.
        a_.bind(a_.win_exit_);
        bytes({0x48, 0x89, 0xF9});                      // mov rcx, rdi
        bytes({0x48, 0x83, 0xE4, 0xF0});                // and rsp, -16
        bytes({0x48, 0x83, 0xEC, 0x20});                // sub rsp, 32
        a_.call_iat(3);                                 // ExitProcess
        bytes({0x0F, 0x0B});                            // ud2
        // mmap(rsi=độ dài) -> VirtualAlloc(NULL, rsi, MEM_RESERVE|MEM_COMMIT, PAGE_READWRITE)
        a_.bind(a_.win_mmap_);
        win_prologue(48);
        bytes({0x31, 0xC9});                            // xor ecx, ecx
        bytes({0x48, 0x8B, 0x55, 0xF0});                // mov rdx, [rbp-16]  (độ dài)
        bytes({0x41, 0xB8});                            // mov r8d, 0x3000
        a_.imm32(0x3000);
        bytes({0x41, 0xB9});                            // mov r9d, 4
        a_.imm32(4);
        a_.call_iat(4);
        win_epilogue();
        // munmap(rdi=địa chỉ, rsi=độ dài) -> VirtualFree(địa chỉ, 0, MEM_RELEASE)
        a_.bind(a_.win_munmap_);
        win_prologue(48);
        bytes({0x48, 0x8B, 0x4D, 0xF8});                // mov rcx, [rbp-8]   (địa chỉ)
        bytes({0x31, 0xD2});                            // xor edx, edx
        bytes({0x41, 0xB8});                            // mov r8d, 0x8000 (MEM_RELEASE)
        a_.imm32(0x8000);
        a_.call_iat(5);                                 // VirtualFree
        win_epilogue();
        // madvise(rdi=địa chỉ, rsi=độ dài, rdx=advice bỏ qua) -> VirtualAlloc(địa chỉ, độ dài, MEM_RESET, PAGE_READWRITE).
        // MEM_RESET: nội dung trang bị bỏ, trang vẫn được cam kết; hệ điều hành lấy lại RAM vật lý của trang đó.
        a_.bind(a_.win_madvise_);
        win_prologue(48);
        bytes({0x48, 0x8B, 0x4D, 0xF8});                // mov rcx, [rbp-8]   (địa chỉ)
        bytes({0x48, 0x8B, 0x55, 0xF0});                // mov rdx, [rbp-16]  (độ dài)
        bytes({0x41, 0xB8});                            // mov r8d, 0x80000 (MEM_RESET)
        a_.imm32(0x80000);
        bytes({0x41, 0xB9});                            // mov r9d, 4 (PAGE_READWRITE)
        a_.imm32(4);
        a_.call_iat(4);                                 // VirtualAlloc
        win_epilogue();
        // open(path=rdi, flags=rsi, mode=rdx) -> CreateFileA; ra HANDLE hoặc -1 (INVALID_HANDLE_VALUE).
        // Quyền: O_RDONLY -> GENERIC_READ, O_WRONLY -> GENERIC_WRITE, O_RDWR -> cả hai.
        // Tạo/cắt: O_CREAT|O_TRUNC -> CREATE_ALWAYS, O_CREAT -> OPEN_ALWAYS, O_TRUNC -> TRUNCATE_EXISTING, else OPEN_EXISTING.
        a_.bind(a_.win_open_);
        {
            int no_r = a_.new_label(), no_w = a_.new_label(), not_creat = a_.new_label(), disp_done = a_.new_label();
            win_prologue(64);
            bytes({0x48, 0x8B, 0x4D, 0xF8});            // mov rcx, [rbp-8]   (đường dẫn)
            bytes({0x8B, 0x45, 0xF0});                  // mov eax, [rbp-16]  (flags)
            bytes({0x83, 0xE0, 0x03});                  // and eax, 3
            bytes({0x45, 0x31, 0xC0});                  // xor r8d, r8d
            bytes({0x83, 0xF8, 0x01});                  // cmp eax, 1
            a_.jcc(0x84, no_r);                         // je: không phải O_WRONLY -> không thêm GENERIC_READ
            bytes({0x41, 0xB8});                        // mov r8d, 0x80000000 (GENERIC_READ)
            a_.imm32(static_cast<std::int32_t>(0x80000000u));
            a_.bind(no_r);
            bytes({0x83, 0xF8, 0x00});                  // cmp eax, 0
            a_.jcc(0x84, no_w);                         // je: O_RDONLY -> không thêm GENERIC_WRITE
            bytes({0x41, 0x81, 0xC8});                  // or r8d, 0x40000000 (GENERIC_WRITE)
            a_.imm32(0x40000000);
            a_.bind(no_w);
            bytes({0x44, 0x89, 0xC2});                  // mov edx, r8d       (dwDesiredAccess)
            bytes({0x8B, 0x45, 0xF0});                  // mov eax, [rbp-16]  (flags, nạp lại)
            bytes({0x41, 0xBA});                        // mov r10d, 3 (OPEN_EXISTING)
            a_.imm32(3);
            bytes({0xA9});                              // test eax, 0x40 (O_CREAT)
            a_.imm32(0x40);
            a_.jcc(0x84, not_creat);
            bytes({0x41, 0xBA});                        // mov r10d, 4 (OPEN_ALWAYS)
            a_.imm32(4);
            bytes({0xA9});                              // test eax, 0x200 (O_TRUNC)
            a_.imm32(0x200);
            a_.jcc(0x84, disp_done);
            bytes({0x41, 0xBA});                        // mov r10d, 2 (CREATE_ALWAYS)
            a_.imm32(2);
            a_.jmp(disp_done);
            a_.bind(not_creat);
            bytes({0xA9});                              // test eax, 0x200 (O_TRUNC)
            a_.imm32(0x200);
            a_.jcc(0x84, disp_done);
            bytes({0x41, 0xBA});                        // mov r10d, 5 (TRUNCATE_EXISTING)
            a_.imm32(5);
            a_.bind(disp_done);
            bytes({0x44, 0x89, 0x54, 0x24, 0x20});      // mov [rsp+32], r10d (dwCreationDisposition)
            bytes({0x41, 0xB8});                        // mov r8d, 3 (FILE_SHARE_READ|WRITE)
            a_.imm32(3);
            bytes({0x45, 0x31, 0xC9});                  // xor r9d, r9d       (lpSecurityAttributes)
            bytes({0xC7, 0x44, 0x24, 0x28});            // mov dword [rsp+40], 0x80 (FILE_ATTRIBUTE_NORMAL)
            a_.imm32(0x80);
            bytes({0x48, 0xC7, 0x44, 0x24, 0x30});      // mov qword [rsp+48], 0 (hTemplateFile)
            a_.imm32(0);
            a_.call_iat(6);                             // CreateFileA
            win_epilogue();
        }
        // close(fd=rdi) -> CloseHandle; 0 nếu được, -1 nếu lỗi.
        a_.bind(a_.win_close_);
        {
            int fail = a_.new_label(), done = a_.new_label();
            win_prologue(48);
            bytes({0x48, 0x8B, 0x4D, 0xF8});            // mov rcx, [rbp-8]
            a_.call_iat(7);                             // CloseHandle
            bytes({0x85, 0xC0});                        // test eax, eax
            a_.jcc(0x84, fail);                         // je: lỗi
            bytes({0x31, 0xC0});                        // xor eax, eax
            a_.jmp(done);
            a_.bind(fail);
            bytes({0x48, 0xC7, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF});  // mov rax, -1
            a_.bind(done);
            win_epilogue();
        }
        // lseek(fd=rdi, offset=rsi, whence=rdx) -> SetFilePointerEx; ra vị trí mới hoặc -1.
        a_.bind(a_.win_lseek_);
        {
            int fail = a_.new_label(), done = a_.new_label();
            win_prologue(48);
            bytes({0x48, 0x8B, 0x4D, 0xF8});            // mov rcx, [rbp-8]   (HANDLE)
            bytes({0x48, 0x8B, 0x55, 0xF0});            // mov rdx, [rbp-16]  (liDistanceToMove)
            bytes({0x4C, 0x8D, 0x44, 0x24, 0x28});      // lea r8, [rsp+40]   (&vị trí mới)
            bytes({0x48, 0xC7, 0x44, 0x24, 0x28});      // mov qword [rsp+40], 0
            a_.imm32(0);
            bytes({0x4C, 0x8B, 0x4D, 0xE8});            // mov r9, [rbp-24]   (dwMoveMethod)
            a_.call_iat(8);                             // SetFilePointerEx
            bytes({0x85, 0xC0});                        // test eax, eax
            a_.jcc(0x84, fail);
            bytes({0x48, 0x8B, 0x44, 0x24, 0x28});      // mov rax, [rsp+40]
            a_.jmp(done);
            a_.bind(fail);
            bytes({0x48, 0xC7, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF});  // mov rax, -1
            a_.bind(done);
            win_epilogue();
        }
    }

    // Đối số dòng lệnh trên Windows (lần gọi đầu): GetCommandLineA được tách thành khối kiểu argv Linux:
    // [argc][argv[0]]...[argv[n-1]][NULL], các chuỗi nối phía sau; tách theo khoảng trắng và dấu nháy kép
    // (dấu nháy không vào chuỗi kết quả, không xử lý dấu gạch chéo ngược). Ô entry trỏ tới khối,
    // nên invocation_count/invocation_arguments dùng y hệt đường Linux. Ghi cờ để không tách lại.
    void emit_win_argv() {
        a_.bind(L_win_argv_);
        int done = a_.new_label(), skip = a_.new_label(), adv = a_.new_label(), tok = a_.new_label(),
            ch = a_.new_label(), notq = a_.new_label(), copy = a_.new_label(), tokend = a_.new_label(),
            end = a_.new_label(), scan = a_.new_label(), scan_done = a_.new_label();
        a_.rip_bss({0x48, 0x8B, 0x05}, static_cast<std::size_t>(argv_flag_));  // mov rax, [flag]
        bytes({0x48, 0x85, 0xC0});                  // test rax, rax
        a_.jcc(0x85, done);                         // jnz: đã tách
        win_prologue(64);
        // Biến cục bộ: [rsp+32] khối, [rsp+40] dòng lệnh, [rsp+48] độ dài dòng lệnh.
        a_.call_iat(9);                             // rax = GetCommandLineA()
        bytes({0x48, 0x89, 0x44, 0x24, 0x28});      // mov [rsp+40], rax
        bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
        bytes({0x31, 0xD2});                        // xor edx, edx
        a_.bind(scan);
        bytes({0x80, 0x3C, 0x16, 0x00});            // cmp byte [rsi+rdx], 0
        a_.jcc(0x84, scan_done);
        bytes({0x48, 0xFF, 0xC2});                  // inc rdx
        a_.jmp(scan);
        a_.bind(scan_done);
        bytes({0x48, 0x89, 0x54, 0x24, 0x30});      // mov [rsp+48], rdx (độ dài)
        bytes({0x48, 0x6B, 0xC2, 0x0B});            // imul rax, rdx, 11  (8*(n+3) con trỏ + 3*n chuỗi)
        bytes({0x48, 0x83, 0xC0, 0x20});            // add rax, 32
        a_.call(L_raw_alloc_);                      // rax = khối mới (zero)
        bytes({0x48, 0x89, 0x44, 0x24, 0x20});      // mov [rsp+32], rax
        bytes({0x48, 0x8B, 0x7C, 0x24, 0x20});      // mov rdi, [rsp+32]
        bytes({0x48, 0x8B, 0x44, 0x24, 0x30});      // mov rax, [rsp+48]
        bytes({0x48, 0x83, 0xC0, 0x03});            // add rax, 3
        bytes({0x48, 0xC1, 0xE0, 0x03});            // shl rax, 3
        bytes({0x48, 0x01, 0xC7});                  // add rdi, rax       (dst: sau mảng con trỏ)
        bytes({0x4C, 0x8B, 0x54, 0x24, 0x20});      // mov r10, [rsp+32]
        bytes({0x49, 0x83, 0xC2, 0x08});            // add r10, 8         (argv[0])
        bytes({0x48, 0x8B, 0x74, 0x24, 0x28});      // mov rsi, [rsp+40]  (src)
        bytes({0x45, 0x31, 0xDB});                  // xor r11d, r11d     (n)
        // Vòng ngoài: bỏ khoảng trắng; hết chuỗi thì kết thúc.
        a_.bind(skip);
        bytes({0x0F, 0xB6, 0x0E});                  // movzx ecx, byte [rsi]
        bytes({0x80, 0xF9, 0x00});                  // cmp cl, 0
        a_.jcc(0x84, end);
        bytes({0x80, 0xF9, 0x20});                  // cmp cl, ' '
        a_.jcc(0x84, adv);
        bytes({0x80, 0xF9, 0x09});                  // cmp cl, '\t'
        a_.jcc(0x85, tok);                          // khác khoảng trắng: bắt đầu token
        a_.bind(adv);
        bytes({0x48, 0xFF, 0xC6});                  // inc rsi
        a_.jmp(skip);
        // Bắt đầu token: argv[n] = dst; inq = 0.
        a_.bind(tok);
        bytes({0x4B, 0x89, 0x3C, 0xDA});            // mov [r10+r11*8], rdi
        bytes({0x49, 0xFF, 0xC3});                  // inc r11
        bytes({0x45, 0x31, 0xC9});                  // xor r9d, r9d       (inq)
        a_.bind(ch);
        bytes({0x0F, 0xB6, 0x0E});                  // movzx ecx, byte [rsi]
        bytes({0x84, 0xC9});                        // test cl, cl
        a_.jcc(0x84, tokend);
        bytes({0x80, 0xF9, 0x22});                  // cmp cl, '"'
        a_.jcc(0x85, notq);
        bytes({0x49, 0x83, 0xF1, 0x01});            // xor r9, 1
        bytes({0x48, 0xFF, 0xC6});                  // inc rsi
        a_.jmp(ch);
        a_.bind(notq);
        bytes({0x4D, 0x85, 0xC9});                  // test r9, r9
        a_.jcc(0x85, copy);                         // trong nháy kép: chép cả khoảng trắng
        bytes({0x80, 0xF9, 0x20});                  // cmp cl, ' '
        a_.jcc(0x84, tokend);
        bytes({0x80, 0xF9, 0x09});                  // cmp cl, '\t'
        a_.jcc(0x84, tokend);
        a_.bind(copy);
        bytes({0x88, 0x0F});                        // mov [rdi], cl
        bytes({0x48, 0xFF, 0xC7});                  // inc rdi
        bytes({0x48, 0xFF, 0xC6});                  // inc rsi
        a_.jmp(ch);
        a_.bind(tokend);
        bytes({0xC6, 0x07, 0x00});                  // mov byte [rdi], 0
        bytes({0x48, 0xFF, 0xC7});                  // inc rdi
        a_.jmp(skip);
        // Kết thúc: argv[n] = NULL; argc = n; entry = khối; cờ = 1.
        a_.bind(end);
        bytes({0x4B, 0xC7, 0x04, 0xDA});            // mov qword [r10+r11*8], 0
        a_.imm32(0);
        bytes({0x48, 0x8B, 0x44, 0x24, 0x20});      // mov rax, [rsp+32]
        bytes({0x4C, 0x89, 0x18});                  // mov [rax], r11     (argc)
        a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(entry_off_));   // mov [entry], rax
        bytes({0x48, 0xC7, 0xC0, 0x01, 0x00, 0x00, 0x00});                    // mov rax, 1
        a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(argv_flag_));  // mov [flag], rax
        win_epilogue();
        a_.bind(done);
        bytes({0xC3});                              // ret
    }

    void emit_die() {
        // Vào: rsi = địa chỉ thông báo, rdx = độ dài. Ghi ra stderr rồi thoát mã 1.
        a_.bind(L_die_);
        sys_nr(Sys::Write);              // mov eax, 1 (write)
        bytes({0xBF});              // mov edi, 2 (stderr)
        a_.imm32(2);
        sys_insn(Sys::Write);
        emit_exit_flush();
        sys_nr(Sys::Exit);              // mov eax, 60 (exit)
        bytes({0xBF});              // mov edi, 1
        a_.imm32(1);
        sys_insn(Sys::Exit);
    }
};

}  // namespace

bool parse_target(const std::string& name, Target& out) {
    if (name == "linux-x64") { out = Target::LinuxX64; return true; }
    if (name == "baremetal-x64") { out = Target::BareMetalX64; return true; }
    if (name == "windows-x64") { out = Target::WindowsX64; return true; }
    return false;
}

void compile_to_elf(ast::ProgramNode* program, const std::filesystem::path& out_path, Target target) {
    Gen gen(program, target);
    gen.enable_ffi_if_declared();
    std::vector<std::uint8_t> code = gen.run();
    if (target == Target::WindowsX64) {
        // Slot 0..9 là kernel32 (runtime); slot sau đó là hàm FFI, tra DLL trong kWinFfi.
        const auto& names = gen.import_names();
        const auto& dlls = gen.import_dlls();
        std::vector<vel::native::PeImport> imports;
        for (std::size_t k = 0; k < names.size(); ++k) {
            if (k < win_kernel32().size()) {
                imports.push_back({"kernel32.dll", names[k]});
                continue;
            }
            if (names[k] == "_setmode") {  // runtime nội bộ (không phải foreign của người dùng)
                imports.push_back({"ucrtbase.dll", "_setmode"});
                continue;
            }
            if (!dlls[k].empty()) {  // foreign "tên.dll": import đúng DLL khai báo, tên export = tên foreign
                imports.push_back({dlls[k], names[k]});
                continue;
            }
            const WinFfiFn* f = find_win_ffi(names[k]);
            if (f == nullptr) throw std::runtime_error("FFI Windows: không có '" + names[k] + "' trong bảng");
            imports.push_back({f->dll, f->export_name});
        }
        std::vector<std::uint8_t> pe = vel::native::build_pe_x64(code, gen.ext_refs(), imports, 0,
                                                                 static_cast<std::size_t>(gen.bss_size()));
        vel::native::write_executable(out_path, pe);
        return;
    }
    if (!gen.import_names().empty()) {
        std::vector<std::pair<std::size_t, std::size_t>> calls;
        for (const auto& r : gen.ext_refs()) calls.push_back({r.at, r.slot});
        // Thư viện mặc định + thư viện khai báo qua foreign "tên" (không trùng, giữ thứ tự khai báo).
        std::vector<std::string> needed = {"libc.so.6", "libm.so.6"};
        for (const auto& d : gen.import_dlls()) {
            if (!d.empty() && std::find(needed.begin(), needed.end(), d) == needed.end()) needed.push_back(d);
        }
        std::vector<std::uint8_t> image = vel::native::build_elf_x64_dyn(
            code, 0x400000, static_cast<std::size_t>(gen.bss_size()), calls, gen.import_names(), needed);
        vel::native::write_executable(out_path, image);
        return;
    }
    std::vector<std::uint8_t> image = vel::native::build_elf_x64(code, 0x400000,
                                                                 static_cast<std::size_t>(gen.bss_size()));
    vel::native::write_executable(out_path, image);
}

}  // namespace native
