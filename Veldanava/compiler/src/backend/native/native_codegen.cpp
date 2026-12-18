#include "backend/native/native_codegen.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <initializer_list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "vel/native/x64_elf.h"

// Mô hình sinh mã (đơn giản, đúng trước, nhanh sau):
//   - Mỗi biểu thức đưa kết quả vào rax. Toán hạng trung gian đẩy lên stack.
//   - Hàm: tham số đẩy lên stack trước khi CALL; biến cục bộ ở [rbp - 8k].
//   - Mọi giá trị chiếm 8 byte. i32 luôn được mở rộng dấu (movsxd) sau phép toán.
//   - Con trỏ "ptr i32" là con trỏ "mập" 2 từ: rax = địa chỉ, rdx = con trỏ tới bộ mô tả
//     {lo, hi} của vùng hợp lệ (mảng cục bộ/toàn cục, khối raw_alloc, hoặc ô trong khung cho &x).
//     Mọi lần đọc/ghi qua con trỏ kiểm tra lo <= addr && addr+4 <= hi và rdx != 0.
//   - Runtime (in số, cấp/giải phóng heap, báo lỗi) được viết bằng chính mã máy này.
// Chưa có: GC, chuỗi động, class, import, FFI, mảng toàn cục/tham số/trả về.

namespace native {
namespace {

// ---------------------------------------------------------------- bộ mã hóa ----

class Asm {
public:
    std::vector<std::uint8_t> code;

    int new_label() {
        labels_.push_back(-1);
        return static_cast<int>(labels_.size()) - 1;
    }
    void bind(int label) { labels_[label] = static_cast<long>(code.size()); }

    void bytes(std::initializer_list<std::uint8_t> bs) { code.insert(code.end(), bs.begin(), bs.end()); }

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
        bytes({0xB8, 0x01, 0x00, 0x00, 0x00});  // mov eax, 1 (write)
        bytes({0xBF, 0x01, 0x00, 0x00, 0x00});  // mov edi, 1 (stdout)
        bytes({0x0F, 0x05});                    // syscall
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
    void finish() {
        std::size_t data_base = code.size();
        std::size_t bss_base = data_base + data_.size();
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
constexpr std::size_t kHeapHead = 0;  // đầu danh sách khối heap còn sống (kiểm tra raw_free)
constexpr std::size_t kBssSize = 8;
// Biến toàn cục nằm trong BSS ngay sau kHeapHead, mỗi biến 8 byte.
constexpr std::size_t kGlobalsBase = 8;

// Mã điều kiện cho setcc/jcc (second opcode byte = 0x80 | cc, setcc = 0x90 | cc).
constexpr std::uint8_t CC_E = 0x4, CC_NE = 0x5, CC_L = 0xC, CC_GE = 0xD, CC_LE = 0xE, CC_G = 0xF;

// ------------------------------------------------------------ sinh mã ----------

std::string norm_type(const std::string& t) { return t.empty() ? std::string("origin_integer32") : t; }
bool is_int(const std::string& t) { return t == "origin_integer32" || t == "origin_integer64" || t == "judgment"; }
// Kiểu kết quả của phép số học: i64 nếu có một vế i64, ngược lại i32.
std::string wide(const std::string& lt, const std::string& rt) {
    return (lt == "origin_integer64" || rt == "origin_integer64") ? std::string("origin_integer64") : std::string("origin_integer32");
}
bool is_ptr(const std::string& t) { return t.rfind("spatial_link_core_to ", 0) == 0; }

class Gen {
public:
    explicit Gen(ast::ProgramNode* program) : prog_(program) {}

    std::vector<std::uint8_t> run() {
        // 1. Thu thập hàm; kiểm tra cấu trúc top-level.
        std::vector<ast::Node*> funcs;
        for (auto& stmt : prog_->statements) {
            ast::Node* s = stmt.get();
            if (s->kind == ast::NodeKind::FuncDef) {
                auto* f = static_cast<ast::FuncDefNode*>(s);
                if (f->is_extern) continue;
                add_func(f->name, f->params, f->return_type, f->body.get(), s);
                funcs.push_back(s);
            } else if (s->kind == ast::NodeKind::GenesisDecl &&
                       static_cast<ast::GenesisDeclNode*>(s)->kind == "invoke") {
                auto* f = static_cast<ast::GenesisDeclNode*>(s);
                add_func(f->name, f->params, f->return_type, f->body.get(), s);
                funcs.push_back(s);
            }
        }
        if (funcs_.find("main") == funcs_.end()) {
            throw std::runtime_error("native: không có hàm main");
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
                case ast::NodeKind::NamespaceDecl:
                case ast::NodeKind::ExportDecl:
                case ast::NodeKind::InitializeHeavenStmt:
                    fail(s, "lệnh top-level này chưa được hỗ trợ khi biên dịch native");
                default:
                    // Giống VM: lệnh top-level nằm sau bước gọi main nên không bao giờ chạy.
                    std::cerr << "[native] warning: lệnh top-level dòng " << s->line
                              << " bị bỏ qua (VM cũng không thực thi)\n";
                    break;
            }
        }

        // Nhãn runtime cấp trước để mọi nơi (kể cả hàm người dùng) có thể nhảy tới.
        L_print_int_ = a_.new_label();
        L_raw_alloc_ = a_.new_label();
        L_raw_free_ = a_.new_label();
        L_die_ = a_.new_label();

        // 2. Điểm vào _start: khởi tạo biến toàn cục, gọi main rồi thoát với mã 0.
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
        bytes({0xB8});  // mov eax, 60 (exit)
        a_.imm32(60);
        bytes({0x0F, 0x05});        // syscall

        // 3. Các hàm người dùng.
        for (ast::Node* s : funcs) gen_function(s);

        // 4. Runtime.
        emit_print_int();
        emit_raw_alloc();
        emit_raw_free();
        emit_die();

        a_.finish();
        return a_.code;
    }

    long bss_size() const { return bss_size_; }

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
    };
    struct Func {
        int label;
        std::vector<std::pair<std::string, std::string>> params;
        std::string ret;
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
    long bss_next_ = static_cast<long>(kGlobalsBase);  // đầu vùng trống tiếp theo trong BSS
    int hidden_id_ = 0;
    std::string cur_ret_;
    int cur_line_ = 0;

    int L_print_int_ = -1, L_raw_alloc_ = -1, L_raw_free_ = -1, L_die_ = -1;

    // ---------------------------------------------------------- tiện ích ----

    [[noreturn]] void fail(const ast::Node* n, const std::string& msg) {
        int line = n && n->line > 0 ? n->line : cur_line_;
        if (line > 0) throw std::runtime_error("dòng " + std::to_string(line) + ": " + msg);
        throw std::runtime_error(msg);
    }

    void bytes(std::initializer_list<std::uint8_t> bs) { a_.bytes(bs); }

    void add_func(const std::string& name, const std::vector<std::pair<std::string, std::string>>& params,
                  const std::string& ret, ast::Node* body, ast::Node* at) {
        (void)body;
        if (funcs_.count(name)) fail(at, "hàm '" + name + "' bị khai báo trùng");
        Func f;
        f.label = a_.new_label();
        f.params = params;
        f.ret = ret.empty() ? std::string("nihility") : ret;
        funcs_[name] = f;
    }

    void check_type(const ast::Node* n, const std::string& t) {
        if (t == "origin_integer32" || t == "origin_integer64" || t == "judgment" || t == "spatial_link_core_to origin_integer32") return;
        fail(n, "kiểu '" + t + "' chưa được hỗ trợ khi biên dịch native (chỉ origin_integer32, origin_integer64, bool, ptr origin_integer32)");
    }

    // i32 → i64 là mở rộng không mất dữ liệu (kể cả hằng số). i64 → i32 bị từ chối.
    bool assignable(const std::string& to, const std::string& from) {
        if (to == from) return true;
        if (to == "origin_integer64") return is_int(from);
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
            if (is_ptr(l->type)) a_.rip_bss({0x48, 0x8B, 0x15}, static_cast<std::size_t>(l->disp + 8));
        } else {
            load_local(l->disp);
            if (is_ptr(l->type)) load_local_rdx(l->disp + 8);
        }
    }
    void store_var(const Local* l) {
        if (l->global) {
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(l->disp));  // mov [rip+g], rax
            if (is_ptr(l->type)) a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(l->disp + 8));
        } else {
            store_local(l->disp);
            if (is_ptr(l->type)) store_local_rdx(l->disp + 8);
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
        if (is_ptr(t)) bytes({0x52});  // push rdx
        bytes({0x50});                 // push rax
    }
    // Kiểm tra truy cập i32 qua con trỏ (rax = địa chỉ, rdx = mô tả). Không làm hỏng rcx, rdx, rax.
    void check_access() {
        int ok1 = a_.new_label();
        int ok2 = a_.new_label();
        int ok3 = a_.new_label();
        bytes({0x48, 0x85, 0xD2});  // test rdx, rdx
        a_.jcc(0x85, ok1);          // jne
        die_with("runtime error: con trỏ null được dùng để đọc/ghi");
        a_.bind(ok1);
        bytes({0x4C, 0x8B, 0x02});  // mov r8, [rdx]        (lo)
        bytes({0x4C, 0x39, 0xC0});  // cmp rax, r8
        a_.jcc(0x83, ok2);          // jae: addr >= lo
        die_with("runtime error: con trỏ truy cập ngoài vùng hợp lệ (out of bounds)");
        a_.bind(ok2);
        bytes({0x4C, 0x8D, 0x40, 0x04});  // lea r8, [rax+4]
        bytes({0x4C, 0x3B, 0x42, 0x08});  // cmp r8, [rdx+8]      (hi)
        a_.jcc(0x86, ok3);                // jbe: addr+4 <= hi
        die_with("runtime error: con trỏ truy cập ngoài vùng hợp lệ (out of bounds)");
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
    void die_with(const std::string& msg) {
        std::string full = msg + "\n";
        a_.lea_rsi_data(a_.data_string(full));
        bytes({0xBA});
        a_.imm32(static_cast<std::int32_t>(full.size()));
        a_.jmp(L_die_);
    }

    // ------------------------------------------------------------- hàm ----

    void gen_function(ast::Node* s) {
        const Func& f = funcs_[s->kind == ast::NodeKind::FuncDef
                                   ? static_cast<ast::FuncDefNode*>(s)->name
                                   : static_cast<ast::GenesisDeclNode*>(s)->name];
        ast::Node* body = s->kind == ast::NodeKind::FuncDef ? static_cast<ast::FuncDefNode*>(s)->body.get()
                                                            : static_cast<ast::GenesisDeclNode*>(s)->body.get();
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
        if (f.ret != "nihility" && norm_type(f.ret) != "array[origin_integer32]") check_type(s, f.ret);

        // Tham số: caller đẩy theo thứ tự, nên tham số i nằm ở rbp + 16 + 8*(n-1-i).
        // Tham số đứng sau nằm thấp hơn. Mảng array[i32] chiếm 2 ô: con trỏ tới phần tử
        // (đẩy trước, nằm cao hơn) và độ dài (đẩy sau, nằm thấp hơn).
        long after = 0;
        for (std::size_t i = f.params.size(); i-- > 0;) {
            std::string t = norm_type(f.params[i].second);
            if (t == "array[origin_integer32]") {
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
                bytes({0x48, 0x8D, 0x04, 0x88});                       // lea rax, [rax+rcx*4]
                store_local(d + 8);                                    // hi
                l.desc = d;
                scopes_.back()[f.params[i].first] = with_depth(l);
                after += 2;
            } else if (is_ptr(t)) {
                // Con trỏ tham số: addr ở disp, mô tả ở disp+8 (caller đẩy rdx trước, rax sau).
                check_type(s, t);
                scopes_.back()[f.params[i].first] = with_depth(Local{16 + 8 * after, t});
                after += 2;
            } else {
                check_type(s, t);
                scopes_.back()[f.params[i].first] = with_depth(Local{16 + 8 * after, t});
                after += 1;
            }
        }

        if (body) stmt(body);

        bytes({0x31, 0xC0});  // xor eax, eax (trả 0 nếu không return)
        bytes({0x31, 0xD2});  // xor edx, edx (mô tả con trỏ = 0)
        epilogue();

        long frame = (8L * max_slots_ + 15) & ~15L;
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
                    expr(r->value.get());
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
            default:
                fail(n, "câu lệnh này chưa được hỗ trợ khi biên dịch native");
        }
    }

    // Trả về mảng: rax = con trỏ tới phần tử, rdx = độ dài. Chỉ trả về mảng toàn cục
    // (mảng cục bộ và tham số sẽ thành treo sau khi hàm kết thúc) hoặc kết quả của lời gọi khác.
    void array_return(ast::Node* v) {
        if (v->kind == ast::NodeKind::Identifier) {
            Local* l = find_local(static_cast<ast::IdentifierNode*>(v)->name);
            if (!l || l->type != "array[origin_integer32]") fail(v, "trả về mảng: '" + static_cast<ast::IdentifierNode*>(v)->name + "' không phải mảng");
            if (!l->global) {
                fail(v, "không được trả về mảng cục bộ hoặc tham số mảng khi biên dịch native (chỉ mảng toàn cục)");
            }
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(l->disp));  // lea rax, [rip+arr]
            bytes({0xBA});                                                      // mov edx, len
            a_.imm32(static_cast<std::int32_t>(l->len));
            return;
        }
        if (v->kind == ast::NodeKind::FuncCall) {
            std::string t = expr(v);
            if (t != "array[origin_integer32]") fail(v, "trả về mảng cần lời gọi hàm trả về mảng, nhận '" + t + "'");
            return;
        }
        fail(v, "trả về mảng khi biên dịch native chỉ nhận mảng toàn cục hoặc lời gọi hàm trả về mảng");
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

    // let i32[] b = f(); với f trả về mảng: b là mảng động (ptr + len từ lời gọi).
    void declare_array_from_call(ast::Node* n, const std::string& name, ast::Node* init) {
        std::string t = expr(init);  // rax = ptr, rdx = len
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
        switch (n->kind) {
            case ast::NodeKind::AddressOfExpr:
                return addr_of_global_elem(static_cast<ast::AddressOfExprNode*>(n)->operand.get());
            case ast::NodeKind::UnaryExpr: {
                auto* u = static_cast<ast::UnaryExprNode*>(n);
                return u->op == ast::UnaryOp::AddressOf && addr_of_global_elem(u->operand.get());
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
        if (ix->object->kind != ast::NodeKind::Identifier) fail(n, "chỉ index được mảng cục bộ khi biên dịch native");
        Local* l = find_local(static_cast<ast::IdentifierNode*>(ix->object.get())->name);
        if (!l || l->type != "array[origin_integer32]") fail(n, "chỉ index được mảng array[origin_integer32] khi biên dịch native");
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
        die_with("runtime error: array index out of bounds");
        a_.bind(ok);
        if (l->global) {
            a_.rip_bss({0x48, 0x8D, 0x05}, static_cast<std::size_t>(l->disp));  // lea rax, [rip+bss]
        } else if (l->dyn) {
            bytes({0x48, 0x8B, 0x85});                   // mov rax, [rbp+base] (con trỏ tham số)
            a_.imm32(static_cast<std::int32_t>(l->disp));
        } else {
            lea_local(l->disp);                          // lea rax, [rbp+disp32]
        }
        bytes({0x48, 0x8D, 0x04, 0x90});                 // lea rax, [rax+rdx*4]
        if (l->global) {
            a_.rip_bss({0x48, 0x8D, 0x15}, static_cast<std::size_t>(l->desc));  // lea rdx, [rip+desc]
        } else {
            lea_local_rdx(l->desc);
        }
        return "origin_integer32";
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
            long off = bss_next_;
            bss_next_ += (4 * len + 7) & ~7L;
            long desc_off = bss_next_;
            bss_next_ += 16;
            bss_size_ = bss_next_;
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
        if (is_ptr(norm_type(decl_type))) {
            if (init && !global_ptr_src_ok(init)) {
                fail(g, "con trỏ toàn cục khi biên dịch native chỉ nhận địa chỉ phần tử của mảng toàn cục "
                        "hoặc con trỏ toàn cục khác (không sở hữu bộ nhớ)");
            }
            if (init) {
                std::string it = expr(init);
                if (it != "spatial_link_core_to origin_integer32") fail(g, "con trỏ toàn cục cần 'ptr origin_integer32', nhận '" + it + "'");
            } else {
                mov_rax_imm(0);
                bytes({0x31, 0xD2});  // xor edx, edx
            }
            long off = bss_next_;
            bss_next_ += 16;  // addr + mô tả
            bss_size_ = bss_next_;
            globals_[name] = Local{off, "spatial_link_core_to origin_integer32", true};
            a_.rip_bss({0x48, 0x89, 0x05}, static_cast<std::size_t>(off));
            a_.rip_bss({0x48, 0x89, 0x15}, static_cast<std::size_t>(off + 8));
            return;
        }
        std::string t = decl_type;
        if (init) {
            std::string it = expr(init);
            if (it == "nihility") fail(g, "không thể gán kết quả của hàm không trả về");
            if (is_ptr(it)) fail(g, "biến toàn cục kiểu con trỏ chưa hỗ trợ khi biên dịch native");
            if (t.empty()) {
                t = it;
            } else if (!assignable(norm_type(t), it)) {
                fail(g, "không gán được kiểu '" + it + "' cho '" + name + "' kiểu '" + t + "'");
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
    }

    void for_stmt(ast::ForStmtNode* f) {
        ast::FuncCallNode* call = nullptr;
        if (f->bound && f->bound->kind == ast::NodeKind::FuncCall) {
            call = static_cast<ast::FuncCallNode*>(f->bound.get());
        }
        if (!call || call->name != "domain_span" || call->args.size() != 1) {
            fail(f, "vòng for khi biên dịch native chỉ hỗ trợ range(n)");
        }
        scopes_.emplace_back();
        std::string bt = expr(call->args[0].get());
        if (!is_int(bt)) fail(f, "range() cần số nguyên, nhận '" + bt + "'");
        Local bound = new_slot("#for_bound" + std::to_string(hidden_id_++), "origin_integer32");
        store_local(bound.disp);
        Local it = new_slot(f->iterator, "origin_integer32");
        mov_rax_imm(0);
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

    // switch: so sánh tuần tự, không fallthrough; default chỉ chạy khi không case nào khớp.
    // break thoát switch; continue vẫn áp dụng cho vòng lặp bao ngoài.
    void switch_stmt(ast::SwitchStmtNode* sw) {
        if (sw->is_recognition) fail(sw, "recognition chưa hỗ trợ ở native (Option/Result chưa có); dùng VM");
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

    void declare(ast::Node* n, const std::string& name, const std::string& type_str, ast::Node* init) {
        if (norm_type(type_str) == "array[origin_integer32]") {
            declare_array(n, name, init);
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
            std::string it = expr(init);
            if (it == "nihility") fail(n, "không thể gán kết quả của hàm không trả về");
            if (t.empty()) {
                t = it;
            } else if (!assignable(norm_type(t), it)) {
                std::string hint = (it == "origin_integer64" && norm_type(t) == "origin_integer32") ? " (giá trị ngoài phạm vi origin_integer32)" : "";
                fail(n, "không gán được kiểu '" + it + "' cho '" + name + "' kiểu '" + t + "'" + hint);
            }
        } else {
            mov_rax_imm(0);
            bytes({0x31, 0xD2});  // xor edx, edx (con trỏ không khởi tạo: mô tả = 0)
        }
        t = norm_type(t);
        check_type(n, t);
        long disp;
        if (is_ptr(t)) {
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
        if (!is_int(t)) fail(cond, "điều kiện phải là số nguyên hoặc bool, nhận '" + t + "'");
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
    std::string expr(ast::Node* n) {
        cur_line_ = n->line;
        switch (n->kind) {
            case ast::NodeKind::Literal: {
                auto* lit = static_cast<ast::LiteralNode*>(n);
                if (lit->kind == ast::LiteralKind::Int) {
                    long long v = 0;
                    try {
                        v = std::stoll(lit->value);
                    } catch (...) {
                        fail(n, "số nguyên không hợp lệ: " + lit->value);
                    }
                    mov_rax_imm(v);
                    // Hằng ngoài dải i32 có kiểu i64; gán vào i32 sẽ bị từ chối ở assignable.
                    return (v < INT32_MIN || v > INT32_MAX) ? std::string("origin_integer64") : std::string("origin_integer32");
                }
                if (lit->kind == ast::LiteralKind::Bool) {
                    mov_rax_imm(lit->value == "veracious" ? 1 : 0);
                    return "judgment";
                }
                fail(n, "chuỗi chỉ được dùng trực tiếp trong print() khi biên dịch native");
            }
            case ast::NodeKind::Identifier: {
                auto* id = static_cast<ast::IdentifierNode*>(n);
                Local* l = find_local(id->name);
                if (!l) fail(n, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
                if (l->type == "array[origin_integer32]") fail(n, "mảng không dùng được như giá trị khi biên dịch native (chỉ index và len)");
                load_var(l);
                if (l->bond) {  // đọc tham chiếu = đọc giá trị đích
                    check_access();
                    bytes({0x48, 0x63, 0x00});  // movsxd rax, dword [rax]
                    return "origin_integer32";
                }
                return l->type;
            }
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
                std::string t = index_addr(n, static_cast<ast::IndexExprNode*>(n));
                bytes({0x48, 0x63, 0x00});  // movsxd rax, dword [rax]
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
                if (!is_int(t)) fail(n, "toán tử '-' cần số nguyên");
                bytes({0x48, 0xF7, 0xD8});  // neg rax
                if (t == "origin_integer32") movsxd_eax();
                return t == "origin_integer64" ? std::string("origin_integer64") : std::string("origin_integer32");
            }
            case ast::UnaryOp::Not: {
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '!' cần bool hoặc số nguyên");
                test_rax();
                bytes({0x0F, 0x94, 0xC0});  // sete al
                bytes({0x0F, 0xB6, 0xC0});  // movzx eax, al
                return "judgment";
            }
            case ast::UnaryOp::BitNot: {
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '~' cần số nguyên");
                bytes({0x48, 0xF7, 0xD0});  // not rax (giữ nguyên dải của kiểu)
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
        if (l->global) fail(n, "'&' chưa hỗ trợ biến toàn cục khi biên dịch native");
        if (l->type != "origin_integer32") fail(n, "'&' hiện chỉ hỗ trợ biến origin_integer32 khi biên dịch native");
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
        if (!is_ptr(t) || t != "spatial_link_core_to origin_integer32") fail(n, "'*' cần con trỏ 'ptr origin_integer32', nhận '" + t + "'");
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

    // rax = lhs, rcx = rhs. Kết quả vào rax.
    std::string arith(ast::Node* n, ast::BinaryOp op, const std::string& lt, const std::string& rt) {
        using Op = ast::BinaryOp;
        // Kết quả i32 được cắt về 32 bit (sign-extend); kết quả i64 giữ nguyên 64 bit.
        std::string w = wide(lt, rt);
        auto narrow_if_i32 = [&]() { if (w == "origin_integer32") movsxd_eax(); };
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
                div_sequence(op == Op::Mod, w == "origin_integer64");
                return w;
            case Op::Lt: case Op::Gt: case Op::Le: case Op::Ge: case Op::Eq: case Op::Ne: {
                bool ok = (is_int(lt) && is_int(rt)) || (is_ptr(lt) && lt == rt);
                if (!ok) fail(n, "so sánh giữa '" + lt + "' và '" + rt + "' không hợp lệ");
                bytes({0x48, 0x39, 0xC8});  // cmp rax, rcx
                std::uint8_t cc = op == Op::Lt ? CC_L : op == Op::Gt ? CC_G : op == Op::Le ? CC_LE
                                : op == Op::Ge ? CC_GE : op == Op::Eq ? CC_E : CC_NE;
                bytes({0x0F, static_cast<std::uint8_t>(0x90 | cc), 0xC0});  // setcc al
                bytes({0x0F, 0xB6, 0xC0});                                    // movzx eax, al
                return "judgment";
            }
            case Op::BitAnd:
                require_ints(n, lt, rt, "&");
                bytes({0x48, 0x21, 0xC8});  // and rax, rcx (không làm lệch dải i32)
                return w;
            case Op::BitOr:
                require_ints(n, lt, rt, "|");
                bytes({0x48, 0x09, 0xC8});  // or rax, rcx
                return w;
            case Op::BitXor:
                require_ints(n, lt, rt, "^");
                bytes({0x48, 0x31, 0xC8});  // xor rax, rcx
                return w;
            case Op::Shl:
                require_ints(n, lt, rt, "<<");
                bytes({0x48, 0xD3, 0xE0});  // shl rax, cl
                narrow_if_i32();
                return w;
            case Op::Shr:
                require_ints(n, lt, rt, ">>");
                bytes({0x48, 0xD3, 0xF8});  // sar rax, cl
                return w;
            default:
                fail(n, "toán tử này chưa được hỗ trợ khi biên dịch native");
        }
    }

    void require_ints(ast::Node* n, const std::string& lt, const std::string& rt, const char* op) {
        if (!is_int(lt) || !is_int(rt)) {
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

    std::string assign(ast::BinaryExprNode* b) {
        ast::Node* lhs = b->left.get();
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
            if (lt == "array[origin_integer32]") fail(b, "gán toàn bộ mảng chưa hỗ trợ khi biên dịch native");
            if (l->global && is_ptr(lt) && !global_ptr_src_ok(b->right.get())) {
                fail(b, "con trỏ toàn cục khi biên dịch native chỉ nhận địa chỉ phần tử của mảng toàn cục "
                        "hoặc con trỏ toàn cục khác (không sở hữu bộ nhớ)");
            }
            int rhs_depth = stack_depth(b->right.get());
            std::string rt = expr(b->right.get());
            if (!assignable(lt, rt)) {
                std::string hint = (rt == "origin_integer64" && lt == "origin_integer32") ? " (giá trị ngoài phạm vi origin_integer32)" : "";
                fail(b, "không gán được kiểu '" + rt + "' cho '" + id->name + "' kiểu '" + lt + "'" + hint);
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
            std::string rt = expr(b->right.get());
            if (!assignable("origin_integer32", rt)) fail(b, "phần tử mảng cần origin_integer32, nhận '" + rt + "'");
            bytes({0x50});                     // push rax (giá trị)
            index_addr(b, ix);                 // rax = &a[i]
            bytes({0x59});                     // pop rcx
            bytes({0x89, 0x08});               // mov [rax], ecx
            bytes({0x48, 0x89, 0xC8});         // mov rax, rcx
            return "origin_integer32";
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
        if (!is_int(rt)) fail(b, "chỉ ghi được giá trị origin_integer32/bool qua con trỏ, nhận '" + rt + "'");
        bytes({0x50});                       // push rax (giá trị)
        std::string pt = expr(target);
        if (pt != "spatial_link_core_to origin_integer32") fail(b, "'*' cần con trỏ 'ptr origin_integer32', nhận '" + pt + "'");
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
            if (pt != "spatial_link_core_to origin_integer32") fail(b, "'*' cần con trỏ 'ptr origin_integer32', nhận '" + pt + "'");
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
        if (lt == "array[origin_integer32]") fail(b, "gán ghép trên mảng chưa hỗ trợ khi biên dịch native");
        load_var(l);
        push_val(lt);
        std::string rt = expr(b->right.get());
        bytes({0x48, 0x89, 0xC1});  // mov rcx, rax
        bytes({0x58});              // pop rax
        if (is_ptr(lt)) bytes({0x5A});  // pop rdx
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
        if (!is_int(lt)) fail(b, "toán tử logic cần bool");
        test_rax();
        a_.jcc(is_and ? 0x84 : 0x85, short_label);  // and: jz; or: jnz
        std::string rt = expr(b->right.get());
        if (!is_int(rt)) fail(b, "toán tử logic cần bool");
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
        if (c->name == "revelation") {
            for (std::size_t i = 0; i < c->args.size(); ++i) {
                if (i > 0) write_text(" ");
                ast::Node* arg = c->args[i].get();
                if (arg->kind == ast::NodeKind::Literal &&
                    static_cast<ast::LiteralNode*>(arg)->kind == ast::LiteralKind::String) {
                    write_text(static_cast<ast::LiteralNode*>(arg)->value);
                } else {
                    std::string t = expr(arg);
                    if (!is_int(t) && !is_ptr(t)) fail(arg, "print() không hỗ trợ kiểu '" + t + "' khi biên dịch native");
                    a_.call(L_print_int_);
                }
            }
            write_text("\n");
            bytes({0x31, 0xC0});
            return "nihility";
        }
        if (c->name == "cardinality") {
            if (c->args.size() != 1 || c->args[0]->kind != ast::NodeKind::Identifier) {
                fail(c, "len khi biên dịch native chỉ nhận tên một mảng array[origin_integer32] cục bộ");
            }
            Local* l = find_local(static_cast<ast::IdentifierNode*>(c->args[0].get())->name);
            if (!l || l->type != "array[origin_integer32]") fail(c, "len khi biên dịch native chỉ nhận mảng array[origin_integer32]");
            if (l->dyn) {
                bytes({0x48, 0x8B, 0x85});               // mov rax, [rbp+len]
                a_.imm32(static_cast<std::int32_t>(l->len_disp));
            } else {
                mov_rax_imm(l->len);
            }
            return "origin_integer32";
        }
        if (c->name == "bare_genesis") {
            if (c->args.size() != 1) fail(c, "raw_alloc cần đúng 1 đối số");
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "raw_alloc cần số nguyên");
            a_.call(L_raw_alloc_);
            return "spatial_link_core_to origin_integer32";
        }
        if (c->name == "primordial_release") {
            if (c->args.size() != 1) fail(c, "raw_free cần đúng 1 đối số");
            std::string t = expr(c->args[0].get());
            if (!is_ptr(t)) fail(c, "raw_free cần con trỏ");
            a_.call(L_raw_free_);
            return "nihility";
        }
        auto it = funcs_.find(c->name);
        if (it == funcs_.end()) fail(c, "hàm '" + c->name + "' chưa được hỗ trợ khi biên dịch native");
        const Func& f = it->second;
        if (c->args.size() != f.params.size()) {
            fail(c, "hàm '" + c->name + "' cần " + std::to_string(f.params.size()) + " đối số, nhận " +
                        std::to_string(c->args.size()));
        }
        std::size_t slots = 0;
        for (auto& p : f.params) {
            std::string pn = norm_type(p.second);
            slots += (pn == "array[origin_integer32]" || is_ptr(pn)) ? 2 : 1;
        }
        for (std::size_t i = 0; i < c->args.size(); ++i) {
            std::string pt = norm_type(f.params[i].second);
            if (pt == "array[origin_integer32]") {
                push_array_arg(c, i);
                continue;
            }
            std::string t = expr(c->args[i].get());
            if (!assignable(pt, t)) fail(c, "đối số " + std::to_string(i + 1) + " của '" + c->name + "' cần '" + pt + "', nhận '" + t + "'");
            push_val(t);
        }
        a_.call(f.label);
        if (slots > 0) {
            bytes({0x48, 0x81, 0xC4});  // add rsp, 8*slots
            a_.imm32(static_cast<std::int32_t>(8 * slots));
        }
        return f.ret;
    }

    // Đẩy một mảng làm đối số: con trỏ tới phần tử, rồi độ dài.
    void push_array_arg(ast::FuncCallNode* c, std::size_t i) {
        ast::Node* arg = c->args[i].get();
        if (arg->kind != ast::NodeKind::Identifier) fail(arg, "đối số mảng phải là tên một mảng array[origin_integer32]");
        const std::string& name = static_cast<ast::IdentifierNode*>(arg)->name;
        Local* l = find_local(name);
        if (!l || l->type != "array[origin_integer32]") fail(arg, "đối số '" + name + "' không phải mảng array[origin_integer32]");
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

    void emit_print_int() {
        // Vào: rax = giá trị. In số thập phân (không xuống dòng).
        a_.bind(L_print_int_);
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
        bytes({0xB8, 0x01, 0x00, 0x00, 0x00});  // mov eax, 1
        bytes({0xBF, 0x01, 0x00, 0x00, 0x00});  // mov edi, 1
        bytes({0x0F, 0x05});                    // syscall
        bytes({0x48, 0x81, 0xC4});              // add rsp, 32
        a_.imm32(32);
        bytes({0xC3});
    }

    // raw_alloc: vào rax = số byte (> 0). Ra: rax = địa chỉ người dùng, rdx = header (mô tả).
    // Header 32 byte: [0]=lo (đầu vùng người dùng), [8]=hi (lo + số byte yêu cầu),
    // [16]=tổng kích thước mmap, [24]=khối kế tiếp trong danh sách sống. Người dùng bắt đầu tại +32.
    void emit_raw_alloc() {
        a_.bind(L_raw_alloc_);
        test_rax();
        int bad = a_.new_label();
        int oom = a_.new_label();
        a_.jcc(0x8E, bad);                          // jle
        bytes({0x50});                              // push rax (số byte yêu cầu, lấy lại sau syscall)
        bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
        bytes({0x48, 0x81, 0xC6});                  // add rsi, 4127 (= 4095 + 32, làm tròn trang)
        a_.imm32(4127);
        bytes({0x48, 0x81, 0xE6});                  // and rsi, -4096
        a_.imm32(-4096);
        bytes({0x31, 0xFF});                        // xor edi, edi
        bytes({0xBA});                              // mov edx, 3 (PROT_READ|PROT_WRITE)
        a_.imm32(3);
        bytes({0x41, 0xBA});                        // mov r10d, 0x22 (MAP_PRIVATE|MAP_ANONYMOUS)
        a_.imm32(0x22);
        bytes({0x49, 0xC7, 0xC0});                  // mov r8, -1
        a_.imm32(-1);
        bytes({0x45, 0x31, 0xC9});                  // xor r9d, r9d
        bytes({0xB8});                              // mov eax, 9 (mmap); rsi giữ nguyên qua syscall
        a_.imm32(9);
        bytes({0x0F, 0x05});                        // syscall
        bytes({0x48, 0x3D});                        // cmp rax, -4095
        a_.imm32(-4095);
        a_.jcc(0x83, oom);                          // jae: lỗi mmap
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
        die_with("runtime error: raw_alloc size must be positive");
        a_.bind(oom);
        die_with("runtime error: raw_alloc out of memory");
    }

    // raw_free: vào rax = địa chỉ người dùng, rdx = header (mô tả) từ raw_alloc. rax = 0 thì bỏ qua.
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
        bytes({0x49, 0x89, 0xD0});                  // mov r8, rdx       (header)
        bytes({0x31, 0xD2});                        // xor edx, edx      (prev)
        a_.rip_bss({0x48, 0x8B, 0x3D}, kHeapHead);  // mov rdi, [heap_head]
        a_.bind(loop);
        bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
        a_.jcc(0x84, bad);
        bytes({0x4C, 0x39, 0xC7});                  // cmp rdi, r8
        a_.jcc(0x84, found);                        // je
        bytes({0x48, 0x89, 0xFA});                  // mov rdx, rdi
        bytes({0x48, 0x8B, 0x7F, 0x18});            // mov rdi, [rdi+24]
        a_.jmp(loop);
        a_.bind(found);
        bytes({0x49, 0x3B, 0x00});                  // cmp rax, [r8]    (lo phải bằng địa chỉ)
        a_.jcc(0x85, bad);                          // jne
        bytes({0x48, 0x8B, 0x4F, 0x18});            // mov rcx, [rdi+24]  (kế tiếp)
        bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
        a_.jcc(0x85, mid);
        a_.rip_bss({0x48, 0x89, 0x0D}, kHeapHead);  // mov [heap_head], rcx
        a_.jmp(unmap);
        a_.bind(mid);
        bytes({0x48, 0x89, 0x4A, 0x18});            // mov [rdx+24], rcx
        a_.bind(unmap);
        bytes({0x49, 0x8B, 0x70, 0x10});            // mov rsi, [r8+16]  (tổng kích thước)
        bytes({0x4C, 0x89, 0xC7});                  // mov rdi, r8       (địa chỉ header)
        bytes({0xB8, 0x0B, 0x00, 0x00, 0x00});      // mov eax, 11 (munmap)
        bytes({0x0F, 0x05});                        // syscall
        a_.bind(ret);
        bytes({0xC3});
        a_.bind(bad);
        die_with("runtime error: raw_free of a pointer that is not a live heap block (double free?)");
    }

    void emit_die() {
        // Vào: rsi = địa chỉ thông báo, rdx = độ dài. Ghi ra stderr rồi thoát mã 1.
        a_.bind(L_die_);
        bytes({0xB8});              // mov eax, 1 (write)
        a_.imm32(1);
        bytes({0xBF});              // mov edi, 2 (stderr)
        a_.imm32(2);
        bytes({0x0F, 0x05});
        bytes({0xB8});              // mov eax, 60 (exit)
        a_.imm32(60);
        bytes({0xBF});              // mov edi, 1
        a_.imm32(1);
        bytes({0x0F, 0x05});
    }
};

}  // namespace

void compile_to_elf(ast::ProgramNode* program, const std::filesystem::path& out_path) {
    Gen gen(program);
    std::vector<std::uint8_t> code = gen.run();
    std::vector<std::uint8_t> image = vel::native::build_elf_x64(code, 0x400000,
                                                                 static_cast<std::size_t>(gen.bss_size()));
    vel::native::write_executable(out_path, image);
}

}  // namespace native
