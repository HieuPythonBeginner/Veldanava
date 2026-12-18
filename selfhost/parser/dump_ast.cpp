// Trình in AST chuẩn (C++) để đối chiếu với parser viết bằng Veldanava (selfhost/parser).
// Dùng parser.cpp và lexer.cpp của trình biên dịch C++. Đầu ra là dãy số nguyên, mỗi số một dòng.
//
// Định dạng (đệ quy theo thứ tự trước):
//   nút := kind op nstr nch  str[nstr]  nút[nch]
// Chuỗi (str) là băm: h = (h*31 + byte) mod 1000003, bắt đầu từ 0. Số đếm cũng là số nguyên thường.
// Quy ước op/strs/children của từng loại nút được ghi trong các hàm bên dưới; phía Veldanava phải khớp.
//
// Lỗi cú pháp: in "ERR", thoát mã 2. Lỗi Sanction: in "ERR", thoát mã 1.
#include "frontend/ast/ast.h"
#include "frontend/parser/parser.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

using namespace ast;

static long long hs(const std::string& s) {
    long long h = 0;
    for (unsigned char c : s) h = (h * 31 + c) % 1000003;
    return h;
}

static void out(long long v) { std::printf("%lld\n", v); }

static void emit(const Node* n);

static void emit_list(const std::vector<std::unique_ptr<Node>>& v) {
    for (const auto& x : v) emit(x.get());
}

// Đếm và in khối: kind op, các chuỗi, số con, rồi các con (con được truyền dưới dạng danh sách con thô).
static void header(int kind, long long op, const std::vector<long long>& strs, int nch) {
    out(kind);
    out(op);
    out(static_cast<long long>(strs.size()));
    out(nch);
    for (long long s : strs) out(s);
}

static void emit(const Node* n) {
    if (!n) return;
    switch (n->kind) {
    case NodeKind::Program: {
        auto* p = static_cast<const ProgramNode*>(n);
        std::vector<long long> s;
        s.push_back(static_cast<long long>(p->file_annotations.size()));
        for (const auto& a : p->file_annotations) s.push_back(hs(a));
        long long kwsum = 0;
        for (const auto& k : p->genesis_keywords) kwsum = (kwsum + hs(k)) % 1000003;
        s.push_back(static_cast<long long>(p->genesis_keywords.size()));
        s.push_back(kwsum);
        header(static_cast<int>(NodeKind::Program), p->is_sovereign ? 1 : 0, s, static_cast<int>(p->statements.size()));
        emit_list(p->statements);
        break;
    }
    case NodeKind::Block: {
        auto* b = static_cast<const BlockNode*>(n);
        header(static_cast<int>(NodeKind::Block), 0, {}, static_cast<int>(b->statements.size()));
        emit_list(b->statements);
        break;
    }
    case NodeKind::VarDecl: {
        auto* v = static_cast<const VarDeclNode*>(n);
        std::vector<long long> s{hs(v->name), hs(v->type), static_cast<long long>(v->annotations.size())};
        for (const auto& a : v->annotations) s.push_back(hs(a));
        long long op = (v->is_mutable ? 1 : 0) + (v->is_dragonoid ? 2 : 0) + (v->initializer ? 4 : 0);
        header(static_cast<int>(NodeKind::VarDecl), op, s, v->initializer ? 1 : 0);
        if (v->initializer) emit(v->initializer.get());
        break;
    }
    case NodeKind::BinaryExpr: {
        auto* b = static_cast<const BinaryExprNode*>(n);
        header(static_cast<int>(NodeKind::BinaryExpr), static_cast<long long>(b->op), {}, 2);
        emit(b->left.get());
        emit(b->right.get());
        break;
    }
    case NodeKind::UnaryExpr: {
        auto* u = static_cast<const UnaryExprNode*>(n);
        header(static_cast<int>(NodeKind::UnaryExpr), static_cast<long long>(u->op), {}, 1);
        emit(u->operand.get());
        break;
    }
    case NodeKind::Identifier: {
        auto* id = static_cast<const IdentifierNode*>(n);
        header(static_cast<int>(NodeKind::Identifier), 0, {hs(id->name)}, 0);
        break;
    }
    case NodeKind::MemberExpr: {
        auto* m = static_cast<const MemberExprNode*>(n);
        header(static_cast<int>(NodeKind::MemberExpr), 0, {hs(m->field)}, 1);
        emit(m->object.get());
        break;
    }
    case NodeKind::Literal: {
        auto* l = static_cast<const LiteralNode*>(n);
        header(static_cast<int>(NodeKind::Literal), static_cast<long long>(l->kind), {hs(l->value)}, 0);
        break;
    }
    case NodeKind::ArrayLit: {
        auto* a = static_cast<const ArrayLitNode*>(n);
        header(static_cast<int>(NodeKind::ArrayLit), 0, {}, static_cast<int>(a->elements.size()));
        emit_list(a->elements);
        break;
    }
    case NodeKind::IndexExpr: {
        auto* ix = static_cast<const IndexExprNode*>(n);
        header(static_cast<int>(NodeKind::IndexExpr), 0, {}, 2);
        emit(ix->object.get());
        emit(ix->index.get());
        break;
    }
    case NodeKind::IfStmt: {
        auto* f = static_cast<const IfStmtNode*>(n);
        long long op = 2 * static_cast<long long>(f->elif_chain.size()) + (f->else_block ? 1 : 0);
        int nch = 2 + 2 * static_cast<int>(f->elif_chain.size()) + (f->else_block ? 1 : 0);
        header(static_cast<int>(NodeKind::IfStmt), op, {}, nch);
        emit(f->condition.get());
        emit(f->then_block.get());
        for (const auto& e : f->elif_chain) {
            emit(e.first.get());
            emit(e.second.get());
        }
        if (f->else_block) emit(f->else_block.get());
        break;
    }
    case NodeKind::WhileStmt: {
        auto* w = static_cast<const WhileStmtNode*>(n);
        header(static_cast<int>(NodeKind::WhileStmt), 0, {}, 2);
        emit(w->condition.get());
        emit(w->body.get());
        break;
    }
    case NodeKind::ForStmt: {
        auto* f = static_cast<const ForStmtNode*>(n);
        header(static_cast<int>(NodeKind::ForStmt), f->bound ? 1 : 0, {hs(f->iterator)}, (f->bound ? 1 : 0) + 1);
        if (f->bound) emit(f->bound.get());
        emit(f->body.get());
        break;
    }
    case NodeKind::ReturnStmt: {
        auto* r = static_cast<const ReturnStmtNode*>(n);
        header(static_cast<int>(NodeKind::ReturnStmt), 0, {}, r->value ? 1 : 0);
        if (r->value) emit(r->value.get());
        break;
    }
    case NodeKind::FuncDef: {
        auto* f = static_cast<const FuncDefNode*>(n);
        std::vector<long long> s{hs(f->name), hs(f->return_type), static_cast<long long>(f->params.size())};
        for (const auto& pr : f->params) {
            s.push_back(hs(pr.first));
            s.push_back(hs(pr.second));
        }
        long long op = (f->is_exported ? 2 : 0) + (f->is_extern ? 1 : 0) + (f->body ? 4 : 0);
        header(static_cast<int>(NodeKind::FuncDef), op, s, f->body ? 1 : 0);
        if (f->body) emit(f->body.get());
        break;
    }
    case NodeKind::FuncCall: {
        auto* c = static_cast<const FuncCallNode*>(n);
        std::string qual = c->qualified_name;
        header(static_cast<int>(NodeKind::FuncCall), c->receiver ? 1 : 0, {hs(c->name), hs(qual)},
               (c->receiver ? 1 : 0) + static_cast<int>(c->args.size()));
        if (c->receiver) emit(c->receiver.get());
        emit_list(c->args);
        break;
    }
    case NodeKind::BreakStmt: header(static_cast<int>(NodeKind::BreakStmt), 0, {}, 0); break;
    case NodeKind::ContinueStmt: header(static_cast<int>(NodeKind::ContinueStmt), 0, {}, 0); break;
    case NodeKind::ExprStmt: {
        auto* e = static_cast<const ExprStmtNode*>(n);
        header(static_cast<int>(NodeKind::ExprStmt), e->expression ? 1 : 0, {}, e->expression ? 1 : 0);
        if (e->expression) emit(e->expression.get());
        break;
    }
    case NodeKind::SwitchStmt: {
        auto* s = static_cast<const SwitchStmtNode*>(n);
        std::vector<long long> strs{static_cast<long long>(s->cases.size())};
        int nch = 1;
        for (const auto& c : s->cases) {
            strs.push_back(c.is_default ? 1 : 0);
            strs.push_back(c.pattern ? 1 : 0);
            strs.push_back(c.body ? 1 : 0);
            strs.push_back(hs(c.recog_ctor));
            strs.push_back(hs(c.recog_bind));
            nch += (c.pattern ? 1 : 0) + (c.body ? 1 : 0);
        }
        header(static_cast<int>(NodeKind::SwitchStmt), s->is_recognition ? 1 : 0, strs, nch);
        emit(s->condition.get());
        for (const auto& c : s->cases) {
            if (c.pattern) emit(c.pattern.get());
            if (c.body) emit(c.body.get());
        }
        break;
    }
    case NodeKind::GenesisDecl: {
        auto* g = static_cast<const GenesisDeclNode*>(n);
        std::vector<long long> s{hs(g->kind), hs(g->name), hs(g->return_type),
                                 static_cast<long long>(g->params.size())};
        for (const auto& pr : g->params) {
            s.push_back(hs(pr.first));
            s.push_back(hs(pr.second));
        }
        header(static_cast<int>(NodeKind::GenesisDecl), g->body ? 1 : 0, s, g->body ? 1 : 0);
        if (g->body) emit(g->body.get());
        break;
    }
    case NodeKind::IncorporateStmt: {
        auto* inc = static_cast<const IncorporateNode*>(n);
        std::vector<long long> s{static_cast<long long>(inc->items.size())};
        for (const auto& it : inc->items) {
            s.push_back(hs(it.module));
            s.push_back(it.mode == IncorporateMode::Selective ? 1 : 0);
            s.push_back(static_cast<long long>(it.symbols.size()));
            for (const auto& sym : it.symbols) s.push_back(hs(sym));
        }
        header(static_cast<int>(NodeKind::IncorporateStmt), 0, s, 0);
        break;
    }
    case NodeKind::SanctionBlock: {
        auto* sb = static_cast<const SanctionBlockNode*>(n);
        std::vector<long long> s{static_cast<long long>(sb->operators.size())};
        for (const auto& o : sb->operators) s.push_back(hs(o));
        s.push_back(static_cast<long long>(sb->funcs.size()));
        for (const auto& f : sb->funcs) s.push_back(hs(f));
        header(static_cast<int>(NodeKind::SanctionBlock), 0, s, 0);
        break;
    }
    case NodeKind::GenesisKeywordBlock: {
        auto* kb = static_cast<const GenesisKeywordBlockNode*>(n);
        std::vector<long long> s{static_cast<long long>(kb->keywords.size())};
        for (const auto& k : kb->keywords) s.push_back(hs(k));
        header(static_cast<int>(NodeKind::GenesisKeywordBlock), 0, s, 0);
        break;
    }
    case NodeKind::InitializeHeavenStmt: header(static_cast<int>(NodeKind::InitializeHeavenStmt), 0, {}, 0); break;
    case NodeKind::NamespaceDecl: {
        auto* ns = static_cast<const NamespaceDeclNode*>(n);
        header(static_cast<int>(NodeKind::NamespaceDecl), 0, {hs(ns->name)}, static_cast<int>(ns->body.size()));
        emit_list(ns->body);
        break;
    }
    default:
        // Các loại không do parser tạo ra (Assign, ConstDecl, AddressOf, DerefExpr, FormatString, ...).
        std::printf("UNSUPPORTED %d\n", static_cast<int>(n->kind));
        break;
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    std::unique_ptr<ast::ProgramNode> program;
    try {
        program = parser::parse_source(ss.str());
    } catch (const std::exception&) {
        std::printf("ERR\n");
        return 2;  // lỗi cú pháp
    }
    try {
        parser::validate_sanctions(program.get());
    } catch (const std::exception&) {
        std::printf("ERR\n");
        return 1;  // lỗi Sanction (như main.cpp)
    }
    emit(program.get());
    return 0;
}
