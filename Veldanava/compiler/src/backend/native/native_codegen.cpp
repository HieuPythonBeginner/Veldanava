#include "backend/native/native_codegen.h"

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
//   - Con trỏ "ptr i32" là địa chỉ thô (64-bit) do raw_alloc cấp qua mmap.
//   - Runtime (in số, cấp/giải phóng heap, báo lỗi) được viết bằng chính mã máy này.
// Chưa có: GC, biến toàn cục, chuỗi động, mảng, class, for/switch, import.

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

// Mã điều kiện cho setcc/jcc (second opcode byte = 0x80 | cc, setcc = 0x90 | cc).
constexpr std::uint8_t CC_E = 0x4, CC_NE = 0x5, CC_L = 0xC, CC_GE = 0xD, CC_LE = 0xE, CC_G = 0xF;

// ------------------------------------------------------------ sinh mã ----------

std::string norm_type(const std::string& t) { return t.empty() ? std::string("i32") : t; }
bool is_int(const std::string& t) { return t == "i32" || t == "i64" || t == "bool"; }
// Kiểu kết quả của phép số học: i64 nếu có một vế i64, ngược lại i32.
std::string wide(const std::string& lt, const std::string& rt) {
    return (lt == "i64" || rt == "i64") ? std::string("i64") : std::string("i32");
}
bool is_ptr(const std::string& t) { return t.rfind("ptr ", 0) == 0; }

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
                       static_cast<ast::GenesisDeclNode*>(s)->kind == "func") {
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
                    if (d->kind == "func") break;
                    if (d->kind == "var") {
                        fail(s, "biến top-level '" + d->name + "' chưa được hỗ trợ khi biên dịch native");
                    }
                    fail(s, "khai báo '" + d->kind + "' chưa được hỗ trợ khi biên dịch native");
                }
                case ast::NodeKind::VarDecl:
                    fail(s, "biến top-level '" + static_cast<ast::VarDeclNode*>(s)->name +
                                "' chưa được hỗ trợ khi biên dịch native");
                case ast::NodeKind::IncorporateStmt:
                case ast::NodeKind::ImportStmt:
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

        // 2. Điểm vào _start: gọi main rồi thoát với mã 0.
        a_.call(funcs_["main"].label);
        bytes({0xB8});  // mov eax, 60 (exit)
        a_.imm32(60);
        bytes({0x31, 0xFF});        // xor edi, edi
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

private:
    struct Local {
        long disp;
        std::string type;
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
    std::vector<std::pair<int, int>> loops_;  // (nhãn break, nhãn continue)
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
        f.ret = ret.empty() ? std::string("void") : ret;
        funcs_[name] = f;
    }

    void check_type(const ast::Node* n, const std::string& t) {
        if (t == "i32" || t == "i64" || t == "bool" || t == "ptr i32") return;
        fail(n, "kiểu '" + t + "' chưa được hỗ trợ khi biên dịch native (chỉ i32, i64, bool, ptr i32)");
    }

    // i32 → i64 là mở rộng không mất dữ liệu (kể cả hằng số). i64 → i32 bị từ chối.
    bool assignable(const std::string& to, const std::string& from) {
        if (to == from) return true;
        if (to == "i64") return is_int(from);
        if (from == "i64") return false;
        return is_int(to) && is_int(from);
    }

    Local* find_local(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            auto f = it->find(name);
            if (f != it->end()) return &f->second;
        }
        return nullptr;
    }

    void load_local(long disp) {
        bytes({0x48, 0x8B, 0x85});  // mov rax, [rbp+disp32]
        a_.imm32(static_cast<std::int32_t>(disp));
    }
    void store_local(long disp) {
        bytes({0x48, 0x89, 0x85});  // mov [rbp+disp32], rax
        a_.imm32(static_cast<std::int32_t>(disp));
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

        // Tham số: caller đẩy theo thứ tự, nên tham số i nằm ở rbp + 16 + 8*(n-1-i).
        std::size_t n = f.params.size();
        for (std::size_t i = 0; i < n; ++i) {
            std::string t = norm_type(f.params[i].second);
            check_type(s, t);
            long disp = 16 + 8 * static_cast<long>(n - 1 - i);
            scopes_.back()[f.params[i].first] = Local{disp, t};
        }

        if (body) stmt(body);

        bytes({0x31, 0xC0});  // xor eax, eax (trả 0 nếu không return)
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
                if (d->kind != "var") fail(n, "khai báo '" + d->kind + "' trong thân hàm chưa được hỗ trợ khi biên dịch native");
                declare(n, d->name, d->return_type, d->body.get());
                break;
            }
            case ast::NodeKind::ReturnStmt: {
                auto* r = static_cast<ast::ReturnStmtNode*>(n);
                if (r->value) {
                    expr(r->value.get());
                } else {
                    bytes({0x31, 0xC0});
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
            case ast::NodeKind::BreakStmt:
                if (loops_.empty()) fail(n, "'break' ngoài vòng lặp");
                a_.jmp(loops_.back().first);
                break;
            case ast::NodeKind::ContinueStmt:
                if (loops_.empty()) fail(n, "'continue' ngoài vòng lặp");
                a_.jmp(loops_.back().second);
                break;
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

    void declare(ast::Node* n, const std::string& name, const std::string& type_str, ast::Node* init) {
        std::string t = type_str;
        if (init) {
            std::string it = expr(init);
            if (it == "void") fail(n, "không thể gán kết quả của hàm không trả về");
            if (t.empty()) {
                t = it;
            } else if (!assignable(norm_type(t), it)) {
                std::string hint = (it == "i64" && norm_type(t) == "i32") ? " (giá trị ngoài phạm vi i32)" : "";
                fail(n, "không gán được kiểu '" + it + "' cho '" + name + "' kiểu '" + t + "'" + hint);
            }
        } else {
            mov_rax_imm(0);
        }
        t = norm_type(t);
        check_type(n, t);
        ++slots_;
        if (slots_ > max_slots_) max_slots_ = slots_;
        long disp = -8L * slots_;
        store_local(disp);
        scopes_.back()[name] = Local{disp, t};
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
                    return (v < INT32_MIN || v > INT32_MAX) ? std::string("i64") : std::string("i32");
                }
                if (lit->kind == ast::LiteralKind::Bool) {
                    mov_rax_imm(lit->value == "true" ? 1 : 0);
                    return "bool";
                }
                fail(n, "chuỗi chỉ được dùng trực tiếp trong print() khi biên dịch native");
            }
            case ast::NodeKind::Identifier: {
                auto* id = static_cast<ast::IdentifierNode*>(n);
                Local* l = find_local(id->name);
                if (!l) fail(n, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
                load_local(l->disp);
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
                    return "i32";
                }
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '-' cần số nguyên");
                bytes({0x48, 0xF7, 0xD8});  // neg rax
                if (t == "i32") movsxd_eax();
                return t == "i64" ? std::string("i64") : std::string("i32");
            }
            case ast::UnaryOp::Not: {
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '!' cần bool hoặc số nguyên");
                test_rax();
                bytes({0x0F, 0x94, 0xC0});  // sete al
                bytes({0x0F, 0xB6, 0xC0});  // movzx eax, al
                return "bool";
            }
            case ast::UnaryOp::BitNot: {
                std::string t = expr(operand);
                if (!is_int(t)) fail(n, "toán tử '~' cần số nguyên");
                bytes({0x48, 0xF7, 0xD0});  // not rax (giữ nguyên dải của kiểu)
                return t == "i64" ? std::string("i64") : std::string("i32");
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
        if (operand->kind != ast::NodeKind::Identifier) fail(n, "'&' chỉ áp dụng cho biến cục bộ khi biên dịch native");
        auto* id = static_cast<ast::IdentifierNode*>(operand);
        Local* l = find_local(id->name);
        if (!l) fail(n, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
        if (l->type != "i32") fail(n, "'&' hiện chỉ hỗ trợ biến i32 khi biên dịch native");
        lea_local(l->disp);
        return "ptr " + l->type;
    }

    std::string deref(ast::Node* n, ast::Node* operand) {
        std::string t = expr(operand);
        if (!is_ptr(t) || t != "ptr i32") fail(n, "'*' cần con trỏ 'ptr i32', nhận '" + t + "'");
        bytes({0x48, 0x63, 0x00});  // movsxd rax, dword [rax]
        return "i32";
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
        a_.bytes({0x50});  // push rax
        std::string rt = expr(b->right.get());
        bytes({0x48, 0x89, 0xC1});  // mov rcx, rax
        bytes({0x58});              // pop rax
        return arith(b, op, lt, rt);
    }

    // rax = lhs, rcx = rhs. Kết quả vào rax.
    std::string arith(ast::Node* n, ast::BinaryOp op, const std::string& lt, const std::string& rt) {
        using Op = ast::BinaryOp;
        // Kết quả i32 được cắt về 32 bit (sign-extend); kết quả i64 giữ nguyên 64 bit.
        std::string w = wide(lt, rt);
        auto narrow_if_i32 = [&]() { if (w == "i32") movsxd_eax(); };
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
                div_sequence(op == Op::Mod, w == "i64");
                return w;
            case Op::Lt: case Op::Gt: case Op::Le: case Op::Ge: case Op::Eq: case Op::Ne: {
                bool ok = (is_int(lt) && is_int(rt)) || (is_ptr(lt) && lt == rt);
                if (!ok) fail(n, "so sánh giữa '" + lt + "' và '" + rt + "' không hợp lệ");
                bytes({0x48, 0x39, 0xC8});  // cmp rax, rcx
                std::uint8_t cc = op == Op::Lt ? CC_L : op == Op::Gt ? CC_G : op == Op::Le ? CC_LE
                                : op == Op::Ge ? CC_GE : op == Op::Eq ? CC_E : CC_NE;
                bytes({0x0F, static_cast<std::uint8_t>(0x90 | cc), 0xC0});  // setcc al
                bytes({0x0F, 0xB6, 0xC0});                                    // movzx eax, al
                return "bool";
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
            std::string lt = l->type;
            std::string rt = expr(b->right.get());
            if (!assignable(lt, rt)) {
                std::string hint = (rt == "i64" && lt == "i32") ? " (giá trị ngoài phạm vi i32)" : "";
                fail(b, "không gán được kiểu '" + rt + "' cho '" + id->name + "' kiểu '" + lt + "'" + hint);
            }
            store_local(l->disp);
            return lt;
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
        if (!is_int(rt)) fail(b, "chỉ ghi được giá trị i32/bool qua con trỏ, nhận '" + rt + "'");
        bytes({0x50});                       // push rax (giá trị)
        std::string pt = expr(target);
        if (pt != "ptr i32") fail(b, "'*' cần con trỏ 'ptr i32', nhận '" + pt + "'");
        bytes({0x59});                       // pop rcx (giá trị)
        bytes({0x89, 0x08});                 // mov [rax], ecx
        bytes({0x48, 0x89, 0xC8});           // mov rax, rcx
        return "i32";
    }

    std::string compound(ast::BinaryExprNode* b) {
        using Op = ast::BinaryOp;
        if (b->left->kind != ast::NodeKind::Identifier) fail(b, "toán tử gán ghép chỉ áp dụng cho biến");
        auto* id = static_cast<ast::IdentifierNode*>(b->left.get());
        Local* l = find_local(id->name);
        if (!l) fail(b, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
        Op base = b->op == Op::AddAssign ? Op::Add : b->op == Op::SubAssign ? Op::Sub
                : b->op == Op::MulAssign ? Op::Mul : b->op == Op::DivAssign ? Op::Div : Op::Mod;
        std::string lt = l->type;
        long disp = l->disp;
        load_local(disp);
        a_.bytes({0x50});  // push rax
        std::string rt = expr(b->right.get());
        bytes({0x48, 0x89, 0xC1});  // mov rcx, rax
        bytes({0x58});              // pop rax
        std::string res = arith(b, base, lt, rt);
        if (!assignable(lt, res)) fail(b, "kết quả '" + res + "' không gán được cho '" + id->name + "'");
        store_local(disp);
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
        return "bool";
    }

    // Gọi hàm / builtin. Kết quả ở rax.
    std::string call(ast::FuncCallNode* c) {
        cur_line_ = c->line;
        if (c->name == "print") {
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
            return "void";
        }
        if (c->name == "raw_alloc") {
            if (c->args.size() != 1) fail(c, "raw_alloc cần đúng 1 đối số");
            std::string t = expr(c->args[0].get());
            if (!is_int(t)) fail(c, "raw_alloc cần số nguyên");
            a_.call(L_raw_alloc_);
            return "ptr i32";
        }
        if (c->name == "raw_free") {
            if (c->args.size() != 1) fail(c, "raw_free cần đúng 1 đối số");
            std::string t = expr(c->args[0].get());
            if (!is_ptr(t)) fail(c, "raw_free cần con trỏ");
            a_.call(L_raw_free_);
            return "void";
        }
        auto it = funcs_.find(c->name);
        if (it == funcs_.end()) fail(c, "hàm '" + c->name + "' chưa được hỗ trợ khi biên dịch native");
        const Func& f = it->second;
        if (c->args.size() != f.params.size()) {
            fail(c, "hàm '" + c->name + "' cần " + std::to_string(f.params.size()) + " đối số, nhận " +
                        std::to_string(c->args.size()));
        }
        for (std::size_t i = 0; i < c->args.size(); ++i) {
            std::string t = expr(c->args[i].get());
            std::string pt = norm_type(f.params[i].second);
            if (!assignable(pt, t)) fail(c, "đối số " + std::to_string(i + 1) + " của '" + c->name + "' cần '" + pt + "', nhận '" + t + "'");
            bytes({0x50});  // push rax
        }
        a_.call(f.label);
        if (!c->args.empty()) {
            bytes({0x48, 0x81, 0xC4});  // add rsp, 8*n
            a_.imm32(static_cast<std::int32_t>(8 * c->args.size()));
        }
        return f.ret;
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

    // raw_alloc: vào rax = số byte (> 0). Ra rax = địa chỉ người dùng (sau header 16 byte).
    // Header: [0] tổng kích thước (đã làm tròn trang), [8] khối kế tiếp trong danh sách
    // các khối còn sống. Danh sách chỉ dùng để kiểm tra raw_free; không có GC.
    void emit_raw_alloc() {
        a_.bind(L_raw_alloc_);
        test_rax();
        int bad = a_.new_label();
        int oom = a_.new_label();
        a_.jcc(0x8E, bad);                          // jle
        bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
        bytes({0x48, 0x81, 0xC6});                  // add rsi, 4111 (= 4095 + 16, làm tròn trang)
        a_.imm32(4111);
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
        bytes({0x48, 0x89, 0x30});                  // mov [rax], rsi
        a_.rip_bss({0x48, 0x8B, 0x15}, kHeapHead);  // mov rdx, [heap_head]
        bytes({0x48, 0x89, 0x50, 0x08});            // mov [rax+8], rdx
        a_.rip_bss({0x48, 0x89, 0x05}, kHeapHead);  // mov [heap_head], rax
        bytes({0x48, 0x83, 0xC0, 0x10});            // add rax, 16
        bytes({0xC3});
        a_.bind(bad);
        die_with("runtime error: raw_alloc size must be positive");
        a_.bind(oom);
        die_with("runtime error: raw_alloc out of memory");
    }

    // raw_free: vào rax = con trỏ từ raw_alloc (0 thì bỏ qua). Phải trỏ đúng đầu vùng người
    // dùng của một khối còn sống; ngược lại báo lỗi (double free, con trỏ stack, ...).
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
        bytes({0x4C, 0x8D, 0x40, 0xF0});            // lea r8, [rax-16]  (header)
        bytes({0x31, 0xD2});                        // xor edx, edx      (prev)
        a_.rip_bss({0x48, 0x8B, 0x3D}, kHeapHead);  // mov rdi, [heap_head]
        a_.bind(loop);
        bytes({0x48, 0x85, 0xFF});                  // test rdi, rdi
        a_.jcc(0x84, bad);
        bytes({0x4C, 0x39, 0xC7});                  // cmp rdi, r8
        a_.jcc(0x84, found);                        // je
        bytes({0x48, 0x89, 0xFA});                  // mov rdx, rdi
        bytes({0x48, 0x8B, 0x7F, 0x08});            // mov rdi, [rdi+8]
        a_.jmp(loop);
        a_.bind(found);
        bytes({0x48, 0x8B, 0x4F, 0x08});            // mov rcx, [rdi+8]  (kế tiếp)
        bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
        a_.jcc(0x85, mid);
        a_.rip_bss({0x48, 0x89, 0x0D}, kHeapHead);  // mov [heap_head], rcx
        a_.jmp(unmap);
        a_.bind(mid);
        bytes({0x48, 0x89, 0x4A, 0x08});            // mov [rdx+8], rcx
        a_.bind(unmap);
        bytes({0x49, 0x8B, 0x30});                  // mov rsi, [r8]     (tổng kích thước)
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
    std::vector<std::uint8_t> image = vel::native::build_elf_x64(code, 0x400000, kBssSize);
    vel::native::write_executable(out_path, image);
}

}  // namespace native
