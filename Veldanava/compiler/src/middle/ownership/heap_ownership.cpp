// Kiểm tra quyền sở hữu của con trỏ heap theo luồng điều khiển.
//
// Hợp đồng ngôn ngữ (không có GC; bộ nhớ do người viết quản lý, pass này kiểm tra):
//   - Con trỏ SỞ HỮU: biến `ptr T` nhận giá trị từ bare_genesis(...), từ biến sở hữu khác
//     (move), hoặc từ hàm trả về con trỏ sở hữu. Con trỏ KHÔNG sở hữu: &x, p + i,
//     tham số `ptr T` (mượn), hoặc con trỏ khác không xuất phát từ bare_genesis.
//   - `establish spatial_link_core_to T q = p;` và `q = p;` là MOVE: p không dùng lại được.
//   - primordial_release(p) chỉ nhận biến sở hữu. Sau đó p đã free, không dùng lại được.
//   - `return p;` trong hàm trả về con trỏ sở hữu là chuyển quyền cho người gọi.
//     Khi một hàm có return trả về con trỏ sở hữu thì mọi return ptr của hàm đó phải
//     trả về con trỏ sở hữu.
//   - Con trỏ sở hữu còn sống khi ra khỏi phạm vi (kể cả return, break, continue) là
//     LỖI RÒ RỈ. Không có free ngầm.
//   - Con trỏ sở hữu không được để trong biểu thức tạm (phải gán vào biến).
//   - Các đường đi tới cùng một điểm (nhánh if/switch, thoát vòng lặp) phải có cùng trạng
//     thái cho mọi biến ngoài. Thân vòng lặp (kể cả continue) phải trả về đúng trạng thái
//     lúc vào.
#include "ownership.h"
#include "ast/ast.h"

#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ownership {
namespace {

enum class PtrState { NotOwner, Live, Moved, Freed };
using Snapshot = std::map<int, PtrState>;
// Trường của lớp theo thứ tự khai báo: (tên, có phải con trỏ không).
using ClassFields = std::vector<std::pair<std::string, bool>>;
enum class Val { Other, Owned };

bool starts_with_ptr(const std::string& type) { return type.compare(0, 21, "spatial_link_core_to ") == 0; }

struct Scope {
    std::vector<std::pair<std::string, int>> names;  // id -1: biến không theo dõi
    std::vector<int> owners;                          // mọi con trỏ theo dõi khai báo trong scope
};

struct Ctx {
    bool is_loop = false;     // true: vòng lặp (continue hợp lệ); false: switch
    size_t depth = 0;         // số scope trước khi vào
    Snapshot entry;           // trạng thái lúc vào
    std::vector<Snapshot> breaks;
    std::vector<Snapshot> continues;
};

class Checker {
public:
    Checker(const std::map<std::string, bool>& owned_ret, const std::map<std::string, ClassFields>& cls)
        : owned_ret_(owned_ret), cls_(cls) {}

    bool saw_owned() const { return saw_owned_; }

    void check_function(ast::FuncDefNode* f) {
        if (!f->body) return;  // extern: không có thân
        reset();
        cur_owned_ret_ = starts_with_ptr(f->return_type) && returns_owned(f->name);
        push_scope();
        for (const auto& [name, type] : f->params) add_param(name, type);
        process(f->body.get());
        pop_scope();
    }

    void check_top(ast::ProgramNode* p) {
        reset();
        cur_owned_ret_ = false;
        push_scope();
        for (auto& stmt : p->statements) process(stmt.get());
        pop_scope();
    }

private:
    const std::map<std::string, bool>& owned_ret_;
    const std::map<std::string, ClassFields>& cls_;  // lớp có trường con trỏ (chỉ những lớp này được theo dõi)
    bool saw_owned_ = false;
    bool cur_owned_ret_ = false;
    bool live_ = true;  // điểm hiện tại có thể tới được không
    int next_id_ = 0;
    std::map<int, PtrState> st_;
    std::map<int, std::string> name_of_;
    std::vector<Scope> scopes_;
    std::vector<Ctx> ctxs_;

    [[noreturn]] static void fail(const std::string& msg) { throw std::runtime_error(msg); }

    bool returns_owned(const std::string& name) const {
        auto it = owned_ret_.find(name);
        return it != owned_ret_.end() && it->second;
    }

    void reset() {
        st_.clear();
        scopes_.clear();
        ctxs_.clear();
        live_ = true;
        saw_owned_ = false;
    }

    void push_scope() { scopes_.emplace_back(); }

    void pop_scope() {
        Scope& s = scopes_.back();
        if (live_) {
            for (int id : s.owners) {
                if (st_[id] == PtrState::Live) {
                    fail("con trỏ '" + name_of_[id] +
                         "' vẫn sở hữu bộ nhớ khi ra khỏi phạm vi (rò rỉ): hãy primordial_release trước khi kết thúc khối");
                }
            }
        }
        for (const auto& entry : s.names) {
            if (entry.second >= 0) st_.erase(entry.second);
        }
        scopes_.pop_back();
    }

    // Kiểm tra rò rỉ cho mọi scope từ depth đến hết (dùng khi return/break/continue).
    void leak_check_from(size_t depth) const {
        for (size_t i = depth; i < scopes_.size(); ++i) {
            for (int id : scopes_[i].owners) {
                if (st_.at(id) == PtrState::Live) {
                    fail("con trỏ '" + name_of_.at(id) +
                         "' vẫn sở hữu bộ nhớ khi thoát khỏi phạm vi (return/break/continue gây rò rỉ): hãy primordial_release trước");
                }
            }
        }
    }

    int resolve(const std::string& name) const {
        for (auto s = scopes_.rbegin(); s != scopes_.rend(); ++s) {
            for (auto n = s->names.rbegin(); n != s->names.rend(); ++n) {
                if (n->first == name) return n->second;
            }
        }
        return -1;
    }

    // id nếu `name` là con trỏ đang theo dõi, -1 nếu không.
    int tracked(const std::string& name) const {
        int id = resolve(name);
        return (id >= 0 && st_.count(id)) ? id : -1;
    }

    // Khóa "biến.trường" nếu `n` là h.p với h là biến struct và h.p đang được theo dõi; "" nếu không.
    std::string field_key(ast::Node* n) const {
        if (!n || n->kind != ast::NodeKind::MemberExpr) return "";
        auto* m = static_cast<ast::MemberExprNode*>(n);
        if (!m->object || m->object->kind != ast::NodeKind::Identifier) return "";
        std::string key = static_cast<ast::IdentifierNode*>(m->object.get())->name + "." + m->field;
        return tracked(key) >= 0 ? key : "";
    }

    void use_check(const std::string& name) const {
        int id = tracked(name);
        if (id < 0) return;
        PtrState s = st_.at(id);
        if (s == PtrState::Moved) fail("con trỏ '" + name + "' đã được chuyển quyền (move), không dùng lại được");
        if (s == PtrState::Freed) fail("con trỏ '" + name + "' đã được free, không dùng lại được");
    }

    void add_param(const std::string& name, const std::string& type) {
        if (!starts_with_ptr(type)) {
            scopes_.back().names.push_back({name, cls_.count(type) ? -2 : -1});  // -2: struct có trường con trỏ
            return;
        }
        int id = next_id_++;
        st_[id] = PtrState::NotOwner;  // tham số là mượn: dùng được, không free
        name_of_[id] = name;
        scopes_.back().owners.push_back(id);
        scopes_.back().names.push_back({name, id});
    }

    // Biến struct có trường con trỏ (id -2 trong phạm vi) không được sao chép nguyên giá trị:
    // gán, khai báo khởi tạo từ biến khác, hoặc truyền làm đối số đều nhân đôi quyền sở hữu.
    void struct_copy_check(ast::Node* n) const {
        if (!n || n->kind != ast::NodeKind::Identifier) return;
        const std::string& name = static_cast<ast::IdentifierNode*>(n)->name;
        if (resolve(name) == -2) {
            fail("struct '" + name + "' có trường con trỏ không được sao chép (gán hoặc truyền theo giá trị): quyền sở hữu sẽ bị nhân đôi");
        }
    }

    void eval_arg(ast::Node* n) {
        struct_copy_check(n);
        eval(n);
    }

    // Đánh giá biểu thức ở ngữ cảnh KHÔNG gán: không được tạo con trỏ sở hữu bị bỏ rơi.
    void eval(ast::Node* n) {
        if (!n) return;
        switch (n->kind) {
            case ast::NodeKind::Identifier:
                use_check(static_cast<ast::IdentifierNode*>(n)->name);
                return;
            case ast::NodeKind::BinaryExpr: {
                auto* b = static_cast<ast::BinaryExprNode*>(n);
                if (b->op == ast::BinaryOp::Assign) {
                    assign(b->left.get(), b->right.get());
                    return;
                }
                if (b->op == ast::BinaryOp::And || b->op == ast::BinaryOp::Or) {
                    eval(b->left.get());
                    Snapshot before = st_;
                    eval(b->right.get());  // vế phải có thể không chạy
                    if (st_ != before) {
                        fail("trạng thái con trỏ thay đổi trong vế phải của and/or (có thể không chạy)");
                    }
                    return;
                }
                eval(b->left.get());
                eval(b->right.get());
                return;
            }
            case ast::NodeKind::UnaryExpr:
                eval(static_cast<ast::UnaryExprNode*>(n)->operand.get());
                return;
            case ast::NodeKind::AddressOfExpr:
                eval(static_cast<ast::AddressOfExprNode*>(n)->operand.get());
                return;
            case ast::NodeKind::DerefExpr:
                eval(static_cast<ast::DerefExprNode*>(n)->operand.get());
                return;
            case ast::NodeKind::MemberExpr: {
                std::string fk = field_key(n);
                if (!fk.empty()) use_check(fk);
                eval(static_cast<ast::MemberExprNode*>(n)->object.get());
                return;
            }
            case ast::NodeKind::IndexExpr: {
                auto* idx = static_cast<ast::IndexExprNode*>(n);
                eval(idx->object.get());
                eval(idx->index.get());
                return;
            }
            case ast::NodeKind::ArrayLit:
                for (auto& el : static_cast<ast::ArrayLitNode*>(n)->elements) eval(el.get());
                return;
            case ast::NodeKind::FuncCall:
                if (call(static_cast<ast::FuncCallNode*>(n)) == Val::Owned) {
                    fail("con trỏ sở hữu (từ bare_genesis hoặc hàm trả về con trỏ sở hữu) phải được gán vào biến, nếu không sẽ rò rỉ");
                }
                return;
            case ast::NodeKind::FormatString:
                for (auto& part : static_cast<ast::FormatStringNode*>(n)->parts) {
                    if (part.is_expr) eval(part.expr.get());
                }
                return;
            default:
                return;
        }
    }

    // Đánh giá biểu thức ở ngữ cảnh GÁN: kết quả có thể là con trỏ sở hữu được chuyển quyền.
    Val bind_value(ast::Node* n) {
        if (!n) return Val::Other;
        if (n->kind == ast::NodeKind::Identifier) {
            const std::string& name = static_cast<ast::IdentifierNode*>(n)->name;
            int id = tracked(name);
            if (id < 0) return Val::Other;
            use_check(name);
            if (st_[id] == PtrState::Live) {
                st_[id] = PtrState::Moved;  // move
                return Val::Owned;
            }
            return Val::Other;
        }
        if (n->kind == ast::NodeKind::MemberExpr) {
            std::string fk = field_key(n);
            if (!fk.empty()) {  // chuyển quyền con trỏ ra khỏi trường
                int id = tracked(fk);
                use_check(fk);
                if (st_[id] == PtrState::Live) {
                    st_[id] = PtrState::Moved;
                    return Val::Owned;
                }
                return Val::Other;
            }
        }
        if (n->kind == ast::NodeKind::FuncCall) return call(static_cast<ast::FuncCallNode*>(n));
        eval(n);
        return Val::Other;
    }

    // Lời gọi hàm. Trả về Owned nếu kết quả là con trỏ sở hữu mới.
    Val call(ast::FuncCallNode* c) {
        if (c->receiver) {
            eval(c->receiver.get());
            for (auto& arg : c->args) eval_arg(arg.get());
            return Val::Other;
        }
        if (c->name == "primordial_release") {
            if (c->args.size() != 1) {
                for (auto& arg : c->args) eval_arg(arg.get());
                return Val::Other;
            }
            ast::Node* a = c->args[0].get();
            if (a->kind == ast::NodeKind::Literal && static_cast<ast::LiteralNode*>(a)->value == "0") {
                return Val::Other;  // free(0): không làm gì
            }
            std::string fk = field_key(a);
            if (a->kind != ast::NodeKind::Identifier && fk.empty()) {
                fail("primordial_release chỉ nhận một biến con trỏ sở hữu");
            }
            const std::string name = fk.empty() ? static_cast<ast::IdentifierNode*>(a)->name : fk;
            int id = tracked(name);
            if (id < 0) fail("primordial_release cần biến con trỏ, '" + name + "' không phải con trỏ theo dõi");
            use_check(name);
            if (st_[id] == PtrState::NotOwner) {
                fail("primordial_release: '" + name +
                     "' không sở hữu bộ nhớ (chỉ free con trỏ từ bare_genesis hoặc hàm trả về con trỏ sở hữu)");
            }
            st_[id] = PtrState::Freed;
            return Val::Other;
        }
        for (auto& arg : c->args) eval_arg(arg.get());  // tham số là mượn, không chuyển quyền
        if (c->name == "bare_genesis") return Val::Owned;
        if (returns_owned(c->name)) return Val::Owned;
        return Val::Other;
    }

    void assign(ast::Node* lhs, ast::Node* rhs) {
        struct_copy_check(lhs);
        struct_copy_check(rhs);
        std::string fk = field_key(lhs);
        if (!fk.empty() || (lhs && lhs->kind == ast::NodeKind::Identifier)) {
            const std::string name = fk.empty() ? static_cast<ast::IdentifierNode*>(lhs)->name : fk;
            int id = tracked(name);
            Val v = bind_value(rhs);
            if (id < 0) {
                if (v == Val::Owned) {
                    fail("con trỏ sở hữu phải được gán vào biến con trỏ, '" + name + "' không phải");
                }
                return;
            }
            if (st_[id] == PtrState::Live) {
                fail("ghi đè con trỏ '" + name + "' khi đang sở hữu bộ nhớ: rò rỉ, hãy primordial_release trước");
            }
            st_[id] = v == Val::Owned ? PtrState::Live : PtrState::NotOwner;
            return;
        }
        eval(lhs);
        if (bind_value(rhs) == Val::Owned) {
            fail("con trỏ sở hữu phải được gán vào biến (không ghi vào ô nhớ được)");
        }
    }

    // Biến kiểu lớp có trường con trỏ: mỗi trường con trỏ là một ô sở hữu riêng "biến.trường".
    // Đối số constructor đứng ở vị trí trường con trỏ được chuyển quyền (move).
    void declare_struct(ast::VarDeclNode* d, const ClassFields& fields) {
        ast::Node* init = d->initializer.get();
        bool ctor = init && init->kind == ast::NodeKind::FuncCall;
        ast::FuncCallNode* c = ctor ? static_cast<ast::FuncCallNode*>(init) : nullptr;
        ctor = ctor && !c->receiver && c->qualified_name.empty() && c->name == d->type;
        if (ctor) {
            for (auto& a : c->args) struct_copy_check(a.get());
        } else {
            struct_copy_check(init);
        }
        std::vector<Val> vals(fields.size(), Val::Other);
        if (ctor) {
            for (size_t i = 0; i < c->args.size(); ++i) {
                if (i < fields.size() && fields[i].second) {
                    vals[i] = bind_value(c->args[i].get());
                } else {
                    eval(c->args[i].get());
                }
            }
        } else {
            eval(init);
        }
        scopes_.back().names.push_back({d->name, -2});  // struct có trường con trỏ
        for (size_t i = 0; i < fields.size(); ++i) {
            if (!fields[i].second) continue;
            std::string key = d->name + "." + fields[i].first;
            int id = next_id_++;
            st_[id] = vals[i] == Val::Owned ? PtrState::Live : PtrState::NotOwner;
            name_of_[id] = key;
            scopes_.back().owners.push_back(id);
            scopes_.back().names.push_back({key, id});
        }
    }

    void declare_var(ast::VarDeclNode* d) {
        auto cit = cls_.find(d->type);
        if (cit != cls_.end()) {
            declare_struct(d, cit->second);
            return;
        }
        Val v = bind_value(d->initializer.get());
        int id = -1;
        if (starts_with_ptr(d->type) || v == Val::Owned) {
            id = next_id_++;
            st_[id] = v == Val::Owned ? PtrState::Live : PtrState::NotOwner;
            name_of_[id] = d->name;
            scopes_.back().owners.push_back(id);
        }
        scopes_.back().names.push_back({d->name, id});
    }

    // So sánh các đường đi tới một điểm; mọi biến trong `base` phải cùng trạng thái.
    void merge_into(const Snapshot& base, const std::vector<Snapshot>& cands, const char* where) {
        if (cands.empty()) {
            live_ = false;
            st_ = base;
            return;
        }
        Snapshot result = base;
        for (const auto& [id, state] : base) {
            PtrState agreed = cands[0].count(id) ? cands[0].at(id) : state;
            for (const auto& c : cands) {
                PtrState v = c.count(id) ? c.at(id) : state;
                if (v != agreed) {
                    fail("con trỏ '" + name_of_[id] + "' có trạng thái khác nhau giữa các đường đi (" + where +
                         "): mọi nhánh phải free/chuyển quyền giống nhau");
                }
            }
            result[id] = agreed;
        }
        st_ = result;
        live_ = true;
    }

    // Ngữ cảnh rẽ nhánh: xử lý một nhánh từ trạng thái base, ghi lại trạng thái cuối nếu còn sống.
    void run_branch(const Snapshot& base, ast::Node* body, std::vector<Snapshot>& ends) {
        st_ = base;
        live_ = true;
        process(body);
        if (live_) ends.push_back(st_);
    }

    void do_if(ast::IfStmtNode* s) {
        eval(s->condition.get());
        for (auto& [cond, body] : s->elif_chain) {
            (void)body;
            eval(cond.get());
        }
        Snapshot base = st_;
        std::vector<Snapshot> ends;
        run_branch(base, s->then_block.get(), ends);
        for (auto& [cond, body] : s->elif_chain) {
            (void)cond;
            run_branch(base, body.get(), ends);
        }
        if (s->else_block) {
            run_branch(base, s->else_block.get(), ends);
        } else {
            ends.push_back(base);  // không có else: đường đi không vào nhánh nào
        }
        merge_into(base, ends, "các nhánh if");
    }

    void do_loop(ast::Node* cond, ast::Node* body, const std::string* iterator) {
        eval(cond);
        Snapshot base = st_;
        size_t depth = scopes_.size();
        ctxs_.push_back(Ctx{true, depth, base, {}, {}});
        push_scope();
        if (iterator && !iterator->empty()) scopes_.back().names.push_back({*iterator, -1});
        process(body);
        if (live_) require_same(base, st_, "thân vòng lặp");
        Ctx done = std::move(ctxs_.back());
        ctxs_.pop_back();
        for (const auto& c : done.continues) require_same(base, c, "continue trong vòng lặp");
        pop_scope();
        // Thoát vòng lặp: đường "điều kiện sai" (trạng thái base) cộng các break.
        std::vector<Snapshot> exits = done.breaks;
        exits.push_back(base);
        merge_into(base, exits, "thoát vòng lặp");
    }

    void require_same(const Snapshot& base, const Snapshot& cur, const char* where) const {
        for (const auto& [id, state] : base) {
            PtrState v = cur.count(id) ? cur.at(id) : state;
            if (v != state) {
                fail("con trỏ '" + name_of_.at(id) + "' đổi trạng thái trong " + where +
                     ": vòng lặp phải trả về đúng trạng thái lúc vào");
            }
        }
    }

    void do_switch(ast::SwitchStmtNode* s) {
        eval(s->condition.get());
        Snapshot base = st_;
        ctxs_.push_back(Ctx{false, scopes_.size(), base, {}, {}});
        std::vector<Snapshot> ends;
        bool has_default = false;
        for (auto& c : s->cases) {
            if (c.is_default) has_default = true;
            st_ = base;
            live_ = true;
            eval(c.pattern.get());
            process(c.body.get());
            if (live_) ends.push_back(st_);
        }
        Ctx done = std::move(ctxs_.back());
        ctxs_.pop_back();
        if (!has_default) ends.push_back(base);
        for (auto& b : done.breaks) ends.push_back(b);
        merge_into(base, ends, "các nhánh switch");
    }

    void do_jump(bool is_break) {
        Ctx* target = nullptr;
        for (auto it = ctxs_.rbegin(); it != ctxs_.rend(); ++it) {
            if (is_break || it->is_loop) {
                target = &*it;
                break;
            }
        }
        if (target) {
            leak_check_from(target->depth);
            if (is_break) {
                target->breaks.push_back(st_);
            } else {
                target->continues.push_back(st_);
            }
        }
        live_ = false;
    }

    void do_return(ast::ReturnStmtNode* r) {
        Val v = bind_value(r->value.get());
        if (cur_owned_ret_ && v != Val::Owned) {
            fail("hàm trả về con trỏ sở hữu: mọi return phải trả về con trỏ sở hữu (bare_genesis, biến sở hữu, hoặc hàm trả về con trỏ sở hữu)");
        }
        if (v == Val::Owned) saw_owned_ = true;
        leak_check_from(0);
        live_ = false;
    }

    void process(ast::Node* n) {
        if (!n || !live_) return;  // mã sau return/break/continue không chạy
        switch (n->kind) {
            case ast::NodeKind::VarDecl:
                declare_var(static_cast<ast::VarDeclNode*>(n));
                return;
            case ast::NodeKind::Block: {
                push_scope();
                for (auto& stmt : static_cast<ast::BlockNode*>(n)->statements) process(stmt.get());
                pop_scope();
                return;
            }
            case ast::NodeKind::ExprStmt:
                eval(static_cast<ast::ExprStmtNode*>(n)->expression.get());
                return;
            case ast::NodeKind::IfStmt:
                do_if(static_cast<ast::IfStmtNode*>(n));
                return;
            case ast::NodeKind::WhileStmt: {
                auto* w = static_cast<ast::WhileStmtNode*>(n);
                do_loop(w->condition.get(), w->body.get(), nullptr);
                return;
            }
            case ast::NodeKind::ForStmt: {
                auto* f = static_cast<ast::ForStmtNode*>(n);
                do_loop(f->bound.get(), f->body.get(), &f->iterator);
                return;
            }
            case ast::NodeKind::SwitchStmt:
                do_switch(static_cast<ast::SwitchStmtNode*>(n));
                return;
            case ast::NodeKind::ReturnStmt:
                do_return(static_cast<ast::ReturnStmtNode*>(n));
                return;
            case ast::NodeKind::BreakStmt:
                do_jump(true);
                return;
            case ast::NodeKind::ContinueStmt:
                do_jump(false);
                return;
            case ast::NodeKind::NamespaceDecl:
                for (auto& stmt : static_cast<ast::NamespaceDeclNode*>(n)->body) process(stmt.get());
                return;
            case ast::NodeKind::ExportDecl:
                process(static_cast<ast::ExportDeclNode*>(n)->declaration.get());
                return;
            case ast::NodeKind::FuncDef:
            case ast::NodeKind::GenesisDecl:
            case ast::NodeKind::IncorporateStmt:
            case ast::NodeKind::SanctionBlock:
            case ast::NodeKind::GenesisKeywordBlock:
            case ast::NodeKind::InitializeHeavenStmt:
                return;  // hàm được kiểm tra riêng; các khai báo khác không chứa con trỏ theo dõi
            default:
                eval(n);  // BinaryExpr, FuncCall, Identifier, ... ở vị trí câu lệnh
                return;
        }
    }
};

// Lớp (genus/composaggregate) ở cấp chương trình có ít nhất một trường con trỏ.
void collect_classes(ast::Node* n, std::map<std::string, ClassFields>& out) {
    if (!n) return;
    switch (n->kind) {
        case ast::NodeKind::Program:
            for (auto& stmt : static_cast<ast::ProgramNode*>(n)->statements) collect_classes(stmt.get(), out);
            return;
        case ast::NodeKind::NamespaceDecl:
            for (auto& stmt : static_cast<ast::NamespaceDeclNode*>(n)->body) collect_classes(stmt.get(), out);
            return;
        case ast::NodeKind::ExportDecl:
            collect_classes(static_cast<ast::ExportDeclNode*>(n)->declaration.get(), out);
            return;
        case ast::NodeKind::GenesisDecl: {
            auto* g = static_cast<ast::GenesisDeclNode*>(n);
            if ((g->kind != "genus" && g->kind != "composaggregate") || !g->body ||
                g->body->kind != ast::NodeKind::Block) {
                return;
            }
            ClassFields fields;
            bool any_ptr = false;
            for (auto& m : static_cast<ast::BlockNode*>(g->body.get())->statements) {
                if (m->kind != ast::NodeKind::VarDecl) continue;
                auto* fd = static_cast<ast::VarDeclNode*>(m.get());
                bool is_ptr = starts_with_ptr(fd->type);
                fields.push_back({fd->name, is_ptr});
                any_ptr = any_ptr || is_ptr;
            }
            if (any_ptr) out[g->name] = fields;
            return;
        }
        default:
            return;
    }
}

void collect_functions(ast::Node* n, std::vector<ast::FuncDefNode*>& out) {
    if (!n) return;
    switch (n->kind) {
        case ast::NodeKind::Program:
            for (auto& stmt : static_cast<ast::ProgramNode*>(n)->statements) collect_functions(stmt.get(), out);
            return;
        case ast::NodeKind::NamespaceDecl:
            for (auto& stmt : static_cast<ast::NamespaceDeclNode*>(n)->body) collect_functions(stmt.get(), out);
            return;
        case ast::NodeKind::ExportDecl:
            collect_functions(static_cast<ast::ExportDeclNode*>(n)->declaration.get(), out);
            return;
        case ast::NodeKind::FuncDef:
            out.push_back(static_cast<ast::FuncDefNode*>(n));
            return;
        default:
            return;
    }
}

}  // namespace

void check_heap(ast::Node* program) {
    if (!program || program->kind != ast::NodeKind::Program) return;
    std::vector<ast::FuncDefNode*> funcs;
    collect_functions(program, funcs);
    std::map<std::string, ClassFields> cls_ptr;
    collect_classes(program, cls_ptr);

    // Pha 1: hàm nào trả về con trỏ sở hữu. Lặp tới điểm cố định; lỗi ở pha này bị bỏ qua
    // (pha 2 sẽ báo lỗi thật).
    std::map<std::string, bool> owned_ret;
    for (auto* f : funcs) owned_ret[f->name] = false;
    for (size_t iter = 0; iter <= funcs.size(); ++iter) {
        bool changed = false;
        for (auto* f : funcs) {
            if (!starts_with_ptr(f->return_type) || owned_ret[f->name]) continue;
            Checker c(owned_ret, cls_ptr);
            try {
                c.check_function(f);
            } catch (const std::runtime_error&) {
            }
            if (c.saw_owned()) {
                owned_ret[f->name] = true;
                changed = true;
            }
        }
        if (!changed) break;
    }

    // Pha 2: kiểm tra đầy đủ, báo lỗi đầu tiên.
    for (auto* f : funcs) {
        Checker c(owned_ret, cls_ptr);
        c.check_function(f);
    }
    Checker top(owned_ret, cls_ptr);
    top.check_top(static_cast<ast::ProgramNode*>(program));
}

}  // namespace ownership
