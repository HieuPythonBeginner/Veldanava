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
constexpr std::size_t kGcHead = 0;     // đầu danh sách khối heap đang sống
constexpr std::size_t kGcLive = 8;     // tổng byte các khối đang sống
constexpr std::size_t kGcLimit = 16;   // ngưỡng kích hoạt GC
constexpr std::size_t kStackTop = 24;  // rsp lúc _start (đáy stack để quét)
constexpr std::size_t kBssSize = 32;
constexpr std::int32_t kGcMinLimit = 1 << 20;  // 1 MiB

// Mã điều kiện cho setcc/jcc (second opcode byte = 0x80 | cc, setcc = 0x90 | cc).
constexpr std::uint8_t CC_E = 0x4, CC_NE = 0x5, CC_L = 0xC, CC_GE = 0xD, CC_LE = 0xE, CC_G = 0xF;

// ------------------------------------------------------------ sinh mã ----------

std::string norm_type(const std::string& t) { return t.empty() ? std::string("i32") : t; }
bool is_int(const std::string& t) { return t == "i32" || t == "bool"; }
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
        L_gc_ = a_.new_label();
        L_mark_ = a_.new_label();

        // 2. Điểm vào _start: ghi đáy stack, ngưỡng GC; gọi main rồi thoát với mã 0.
        emit_start_prologue();
        a_.call(funcs_["main"].label);
        bytes({0xB8});  // mov eax, 60 (exit)
        a_.imm32(60);
        bytes({0x31, 0xFF});        // xor edi, edi
        bytes({0x0F, 0x05});        // syscall

        // 3. Các hàm người dùng.
        for (ast::Node* s : funcs) gen_function(s);

        // 4. Runtime.
        emit_print_int();
        emit_mark_candidate();
        emit_gc_collect();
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
    int L_gc_ = -1, L_mark_ = -1;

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
        if (t == "i32" || t == "bool" || t == "ptr i32") return;
        fail(n, "kiểu '" + t + "' chưa được hỗ trợ khi biên dịch native (chỉ i32, bool, ptr i32)");
    }

    bool assignable(const std::string& to, const std::string& from) {
        return (is_int(to) && is_int(from)) || to == from;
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
                fail(n, "không gán được kiểu '" + it + "' cho '" + name + "' kiểu '" + t + "'");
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
                    if (v < INT32_MIN || v > INT32_MAX) fail(n, "số nguyên ngoài phạm vi i32: " + lit->value);
                    mov_rax_imm(v);
                    return "i32";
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
                movsxd_eax();
                return "i32";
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
                bytes({0x48, 0xF7, 0xD0});  // not rax
                return "i32";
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
                movsxd_eax();
                return "i32";
            case Op::Sub:
                if (is_ptr(lt) && is_int(rt)) {
                    scale4(0);
                    bytes({0x48, 0x29, 0xC8});  // sub rax, rcx
                    return lt;
                }
                require_ints(n, lt, rt, "-");
                bytes({0x48, 0x29, 0xC8});  // sub rax, rcx
                movsxd_eax();
                return "i32";
            case Op::Mul:
                require_ints(n, lt, rt, "*");
                bytes({0x48, 0x0F, 0xAF, 0xC1});  // imul rax, rcx
                movsxd_eax();
                return "i32";
            case Op::Div:
            case Op::Mod:
                require_ints(n, lt, rt, op == Op::Div ? "/" : "%");
                div_sequence(op == Op::Mod);
                return "i32";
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
                bytes({0x48, 0x21, 0xC8});  // and rax, rcx
                return "i32";
            case Op::BitOr:
                require_ints(n, lt, rt, "|");
                bytes({0x48, 0x09, 0xC8});  // or rax, rcx
                return "i32";
            case Op::BitXor:
                require_ints(n, lt, rt, "^");
                bytes({0x48, 0x31, 0xC8});  // xor rax, rcx
                return "i32";
            case Op::Shl:
                require_ints(n, lt, rt, "<<");
                bytes({0x48, 0xD3, 0xE0});  // shl rax, cl
                movsxd_eax();
                return "i32";
            case Op::Shr:
                require_ints(n, lt, rt, ">>");
                bytes({0x48, 0xD3, 0xF8});  // sar rax, cl
                return "i32";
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

    void div_sequence(bool mod) {
        bytes({0x85, 0xC9});  // test ecx, ecx
        int ok = a_.new_label();
        a_.jcc(0x85, ok);     // jnz
        die_with("runtime error: division by zero");
        a_.bind(ok);
        bytes({0x83, 0xF9, 0xFF});  // cmp ecx, -1 (tránh #DE khi INT_MIN / -1)
        int normal = a_.new_label();
        int done = a_.new_label();
        a_.jcc(0x85, normal);       // jne
        if (mod) {
            bytes({0x31, 0xC0});    // xor eax, eax
        } else {
            bytes({0xF7, 0xD8});    // neg eax
        }
        a_.jmp(done);
        a_.bind(normal);
        bytes({0x99});              // cdq
        bytes({0xF7, 0xF9});        // idiv ecx
        if (mod) bytes({0x89, 0xD0});  // mov eax, edx
        a_.bind(done);
        movsxd_eax();
    }

    std::string assign(ast::BinaryExprNode* b) {
        ast::Node* lhs = b->left.get();
        if (lhs->kind == ast::NodeKind::Identifier) {
            auto* id = static_cast<ast::IdentifierNode*>(lhs);
            Local* l = find_local(id->name);
            if (!l) fail(b, "biến '" + id->name + "' không tồn tại trong phạm vi hiện tại");
            std::string lt = l->type;
            std::string rt = expr(b->right.get());
            if (!assignable(lt, rt)) fail(b, "không gán được kiểu '" + rt + "' cho '" + id->name + "' kiểu '" + lt + "'");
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

    // _start: lưu đáy stack (để GC quét stack) và đặt ngưỡng GC ban đầu.
    void emit_start_prologue() {
        a_.rip_bss({0x48, 0x89, 0x25}, kStackTop);  // mov [stack_top], rsp
        bytes({0x48, 0xC7, 0xC0});                  // mov rax, 1 MiB
        a_.imm32(kGcMinLimit);
        a_.rip_bss({0x48, 0x89, 0x05}, kGcLimit);   // mov [gc_limit], rax
    }

    // mark_candidate: rax = một từ có thể là con trỏ. Nếu trỏ vào trong một khối
    // đang sống (kể cả con trỏ giữa khối) thì đánh dấu khối = 1 (chưa quét nội dung).
    // Chỉ dùng rax, rcx, rdx, rsi, r8; giữ nguyên rdi, r9, r10.
    void emit_mark_candidate() {
        a_.bind(L_mark_);
        a_.rip_bss({0x48, 0x8B, 0x35}, kGcHead);    // mov rsi, [gc_head]
        int loop = a_.new_label();
        int next = a_.new_label();
        int ret = a_.new_label();
        a_.bind(loop);
        bytes({0x48, 0x85, 0xF6});                  // test rsi, rsi
        a_.jcc(0x84, ret);                          // jz
        bytes({0x48, 0x8D, 0x56, 0x18});            // lea rdx, [rsi+24]   (đầu vùng người dùng)
        bytes({0x48, 0x39, 0xD0});                  // cmp rax, rdx
        a_.jcc(0x82, next);                         // jb: nhỏ hơn đầu vùng
        bytes({0x48, 0x8B, 0x0E});                  // mov rcx, [rsi]      (tổng kích thước)
        bytes({0x4C, 0x8D, 0x04, 0x0E});            // lea r8, [rsi+rcx]   (cuối khối)
        bytes({0x4C, 0x39, 0xC0});                  // cmp rax, r8
        a_.jcc(0x83, next);                         // jae: ngoài khối
        bytes({0x48, 0x83, 0x7E, 0x10, 0x00});      // cmp qword [rsi+16], 0
        a_.jcc(0x85, ret);                          // jne: đã đánh dấu
        bytes({0x48, 0xC7, 0x46, 0x10, 0x01, 0x00, 0x00, 0x00});  // mov qword [rsi+16], 1
        a_.bind(ret);
        bytes({0xC3});
        a_.bind(next);
        bytes({0x48, 0x8B, 0x76, 0x08});            // mov rsi, [rsi+8]
        a_.jmp(loop);
    }

    // gc_collect: mark-sweep bảo thủ. Gốc là mọi từ trên stack (từ rsp tới đáy).
    // Trạng thái đánh dấu: 0 = chưa thấy, 1 = đã thấy nhưng chưa quét nội dung, 2 = đã quét.
    void emit_gc_collect() {
        a_.bind(L_gc_);
        // 1. Xóa dấu.
        a_.rip_bss({0x48, 0x8B, 0x35}, kGcHead);    // mov rsi, [gc_head]
        int clr = a_.new_label();
        int clr_done = a_.new_label();
        a_.bind(clr);
        bytes({0x48, 0x85, 0xF6});                  // test rsi, rsi
        a_.jcc(0x84, clr_done);
        bytes({0x48, 0xC7, 0x46, 0x10, 0x00, 0x00, 0x00, 0x00});  // mov qword [rsi+16], 0
        bytes({0x48, 0x8B, 0x76, 0x08});            // mov rsi, [rsi+8]
        a_.jmp(clr);
        a_.bind(clr_done);

        // 2. Quét stack: rdi chạy từ rsp tới stack_top.
        bytes({0x48, 0x89, 0xE7});                  // mov rdi, rsp
        int scan = a_.new_label();
        int scan_done = a_.new_label();
        a_.bind(scan);
        a_.rip_bss({0x48, 0x3B, 0x3D}, kStackTop);  // cmp rdi, [stack_top]
        a_.jcc(0x83, scan_done);                    // jae
        bytes({0x48, 0x8B, 0x07});                  // mov rax, [rdi]
        a_.call(L_mark_);
        bytes({0x48, 0x83, 0xC7, 0x08});            // add rdi, 8
        a_.jmp(scan);
        a_.bind(scan_done);

        // 3. Lan truyền: quét nội dung các khối đánh dấu 1 cho tới khi không còn khối mới.
        int outer = a_.new_label();
        int loop = a_.new_label();
        int skip = a_.new_label();
        int pass_end = a_.new_label();
        int blk = a_.new_label();
        int blk_done = a_.new_label();
        a_.bind(outer);
        bytes({0x45, 0x31, 0xC9});                  // xor r9d, r9d  (có khối mới?)
        a_.rip_bss({0x48, 0x8B, 0x35}, kGcHead);    // mov rsi, [gc_head]
        a_.bind(loop);
        bytes({0x48, 0x85, 0xF6});                  // test rsi, rsi
        a_.jcc(0x84, pass_end);
        bytes({0x48, 0x83, 0x7E, 0x10, 0x01});      // cmp qword [rsi+16], 1
        a_.jcc(0x85, skip);                         // jne
        bytes({0x48, 0xC7, 0x46, 0x10, 0x02, 0x00, 0x00, 0x00});  // mov qword [rsi+16], 2
        bytes({0x41, 0xB9, 0x01, 0x00, 0x00, 0x00});  // mov r9d, 1
        bytes({0x56});                              // push rsi
        bytes({0x48, 0x8D, 0x7E, 0x18});            // lea rdi, [rsi+24]
        bytes({0x4C, 0x8B, 0x16});                  // mov r10, [rsi]
        bytes({0x49, 0x01, 0xF2});                  // add r10, rsi     (cuối khối)
        a_.bind(blk);
        bytes({0x4C, 0x39, 0xD7});                  // cmp rdi, r10
        a_.jcc(0x83, blk_done);                     // jae
        bytes({0x48, 0x8B, 0x07});                  // mov rax, [rdi]
        a_.call(L_mark_);
        bytes({0x48, 0x83, 0xC7, 0x08});            // add rdi, 8
        a_.jmp(blk);
        a_.bind(blk_done);
        bytes({0x5E});                              // pop rsi
        a_.bind(skip);
        bytes({0x48, 0x8B, 0x76, 0x08});            // mov rsi, [rsi+8]
        a_.jmp(loop);
        a_.bind(pass_end);
        bytes({0x45, 0x85, 0xC9});                  // test r9d, r9d
        a_.jcc(0x85, outer);                        // jnz: còn khối mới

        // 4. Quét: gỡ và giải phóng các khối không được đánh dấu.
        bytes({0x31, 0xD2});                        // xor edx, edx  (prev = 0)
        a_.rip_bss({0x48, 0x8B, 0x35}, kGcHead);    // mov rsi, [gc_head]
        int sw = a_.new_label();
        int sw_done = a_.new_label();
        int sw_keep = a_.new_label();
        int sw_mid = a_.new_label();
        int sw_free = a_.new_label();
        a_.bind(sw);
        bytes({0x48, 0x85, 0xF6});                  // test rsi, rsi
        a_.jcc(0x84, sw_done);
        bytes({0x48, 0x8B, 0x7E, 0x08});            // mov rdi, [rsi+8]  (kế tiếp)
        bytes({0x48, 0x83, 0x7E, 0x10, 0x00});      // cmp qword [rsi+16], 0
        a_.jcc(0x85, sw_keep);                      // jne: còn sống
        bytes({0x48, 0x85, 0xD2});                  // test rdx, rdx
        a_.jcc(0x85, sw_mid);                       // jnz
        a_.rip_bss({0x48, 0x89, 0x3D}, kGcHead);    // mov [gc_head], rdi
        a_.jmp(sw_free);
        a_.bind(sw_mid);
        bytes({0x48, 0x89, 0x7A, 0x08});            // mov [rdx+8], rdi
        a_.bind(sw_free);
        bytes({0x48, 0x8B, 0x0E});                  // mov rcx, [rsi]    (kích thước)
        a_.rip_bss({0x48, 0x29, 0x0D}, kGcLive);    // sub [gc_live], rcx
        bytes({0x52});                              // push rdx
        bytes({0x57});                              // push rdi
        bytes({0x48, 0x89, 0xF7});                  // mov rdi, rsi      (địa chỉ)
        bytes({0x48, 0x89, 0xCE});                  // mov rsi, rcx      (độ dài)
        bytes({0xB8, 0x0B, 0x00, 0x00, 0x00});      // mov eax, 11 (munmap)
        bytes({0x0F, 0x05});                        // syscall
        bytes({0x5F});                              // pop rdi
        bytes({0x5A});                              // pop rdx
        bytes({0x48, 0x89, 0xFE});                  // mov rsi, rdi
        a_.jmp(sw);
        a_.bind(sw_keep);
        bytes({0x48, 0x89, 0xF2});                  // mov rdx, rsi
        bytes({0x48, 0x89, 0xFE});                  // mov rsi, rdi
        a_.jmp(sw);
        a_.bind(sw_done);

        // 5. Ngưỡng mới = max(2 × đang sống, 1 MiB).
        a_.rip_bss({0x48, 0x8B, 0x05}, kGcLive);    // mov rax, [gc_live]
        bytes({0x48, 0x01, 0xC0});                  // add rax, rax
        bytes({0x48, 0x3D});                        // cmp rax, 1 MiB
        a_.imm32(kGcMinLimit);
        int lim_ok = a_.new_label();
        a_.jcc(0x83, lim_ok);                       // jae
        bytes({0xB8});                              // mov eax, 1 MiB
        a_.imm32(kGcMinLimit);
        a_.bind(lim_ok);
        a_.rip_bss({0x48, 0x89, 0x05}, kGcLimit);   // mov [gc_limit], rax
        bytes({0xC3});
    }

    void emit_raw_alloc() {
        // Vào: rax = số byte (> 0). Ra: rax = địa chỉ người dùng (sau header 24 byte).
        // Header: [0] tổng kích thước, [8] khối kế tiếp, [16] dấu GC.
        a_.bind(L_raw_alloc_);
        test_rax();
        int bad = a_.new_label();
        int oom = a_.new_label();
        int nogc = a_.new_label();
        a_.jcc(0x8E, bad);                          // jle
        bytes({0x48, 0x89, 0xC6});                  // mov rsi, rax
        bytes({0x48, 0x81, 0xC6});                  // add rsi, 4119 (= 4095 + 24, làm tròn trang)
        a_.imm32(4119);
        bytes({0x48, 0x81, 0xE6});                  // and rsi, -4096
        a_.imm32(-4096);
        // Chạm ngưỡng: GC trước khi cấp phát.
        a_.rip_bss({0x48, 0x8B, 0x15}, kGcLive);    // mov rdx, [gc_live]
        bytes({0x48, 0x01, 0xF2});                  // add rdx, rsi
        a_.rip_bss({0x48, 0x3B, 0x15}, kGcLimit);   // cmp rdx, [gc_limit]
        a_.jcc(0x86, nogc);                         // jbe
        bytes({0x56});                              // push rsi
        a_.call(L_gc_);
        bytes({0x5E});                              // pop rsi
        a_.bind(nogc);
        bytes({0x31, 0xFF});                        // xor edi, edi
        bytes({0xBA});                              // mov edx, 3 (PROT_READ|PROT_WRITE)
        a_.imm32(3);
        bytes({0x41, 0xBA});                        // mov r10d, 0x22 (MAP_PRIVATE|MAP_ANONYMOUS)
        a_.imm32(0x22);
        bytes({0x49, 0xC7, 0xC0});                  // mov r8, -1
        a_.imm32(-1);
        bytes({0x45, 0x31, 0xC9});                  // xor r9d, r9d
        bytes({0xB8});                              // mov eax, 9 (mmap)
        a_.imm32(9);
        bytes({0x0F, 0x05});                        // syscall
        bytes({0x48, 0x3D});                        // cmp rax, -4095
        a_.imm32(-4095);
        a_.jcc(0x83, oom);                          // jae: lỗi mmap
        bytes({0x48, 0x89, 0xF1});                  // mov rcx, rsi  (tổng kích thước)
        bytes({0x48, 0x89, 0x08});                  // mov [rax], rcx
        a_.rip_bss({0x48, 0x8B, 0x15}, kGcHead);    // mov rdx, [gc_head]
        bytes({0x48, 0x89, 0x50, 0x08});            // mov [rax+8], rdx
        bytes({0x48, 0xC7, 0x40, 0x10, 0x00, 0x00, 0x00, 0x00});  // mov qword [rax+16], 0
        a_.rip_bss({0x48, 0x89, 0x05}, kGcHead);    // mov [gc_head], rax
        a_.rip_bss({0x48, 0x8B, 0x15}, kGcLive);    // mov rdx, [gc_live]
        bytes({0x48, 0x01, 0xCA});                  // add rdx, rcx
        a_.rip_bss({0x48, 0x89, 0x15}, kGcLive);    // mov [gc_live], rdx
        bytes({0x48, 0x83, 0xC0, 0x18});            // add rax, 24
        bytes({0xC3});
        a_.bind(bad);
        die_with("runtime error: raw_alloc size must be positive");
        a_.bind(oom);
        die_with("runtime error: raw_alloc out of memory");
    }

    void emit_raw_free() {
        // Vào: rax = con trỏ từ raw_alloc (0 thì bỏ qua). Phải trỏ đúng đầu vùng người dùng
        // của một khối đang sống; ngược lại báo lỗi.
        a_.bind(L_raw_free_);
        int ret = a_.new_label();
        int bad = a_.new_label();
        int loop = a_.new_label();
        int found = a_.new_label();
        int mid = a_.new_label();
        int unmap = a_.new_label();
        test_rax();
        a_.jcc(0x84, ret);                          // jz
        bytes({0x4C, 0x8D, 0x40, 0xE8});            // lea r8, [rax-24]  (header)
        bytes({0x31, 0xD2});                        // xor edx, edx      (prev)
        a_.rip_bss({0x48, 0x8B, 0x3D}, kGcHead);    // mov rdi, [gc_head]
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
        a_.rip_bss({0x48, 0x89, 0x0D}, kGcHead);    // mov [gc_head], rcx
        a_.jmp(unmap);
        a_.bind(mid);
        bytes({0x48, 0x89, 0x4A, 0x08});            // mov [rdx+8], rcx
        a_.bind(unmap);
        bytes({0x4C, 0x8B, 0x0F});                  // mov r9, [rdi]     (kích thước)
        a_.rip_bss({0x4C, 0x29, 0x0D}, kGcLive);    // sub [gc_live], r9
        bytes({0x4C, 0x89, 0xCE});                  // mov rsi, r9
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
