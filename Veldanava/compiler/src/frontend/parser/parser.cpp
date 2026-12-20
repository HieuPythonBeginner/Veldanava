#include "parser.h"
#include <algorithm>
#include "../lexer/lexer.h"
#include "../../diagnostic.h"
#include "permission_lists.h"
#include <stdexcept>
#include <iostream>
#include <unordered_set>

namespace parser {

Parser::Parser(const std::vector<lexer::Token>& tokens)
    : tokens_(tokens), pos_(0), has_beginning_eden_(false), has_god_mode_(false), has_basic_features_(false) {}

lexer::Token Parser::peek() const {
    if (pos_ < tokens_.size()) return tokens_[pos_];
    return lexer::Token(lexer::TokenType::Eof, "");
}

lexer::Token Parser::prev() const {
    if (pos_ > 0) return tokens_[pos_ - 1];
    return lexer::Token(lexer::TokenType::Eof, "");
}

lexer::Token Parser::advance() {
    return tokens_[pos_++];
}

namespace {
bool is_visibility_token(lexer::TokenType t) {
    return t == lexer::TokenType::Private || t == lexer::TokenType::Protected || t == lexer::TokenType::Public;
}
}  // namespace

static std::string visibility_keyword_name(lexer::TokenType t) {
    if (t == lexer::TokenType::Private) return "Genesis_Imperium";
    if (t == lexer::TokenType::Protected) return "Celestial_Innheritance";
    return "Omniversal_Providence";
}

ast::Visibility Parser::parse_visibility_opt() {
    if (match(lexer::TokenType::Private)) { used_visibilities_.push_back("Genesis_Imperium"); return ast::Visibility::Private; }
    if (match(lexer::TokenType::Protected)) { used_visibilities_.push_back("Celestial_Innheritance"); return ast::Visibility::Protected; }
    if (match(lexer::TokenType::Public)) { used_visibilities_.push_back("Omniversal_Providence"); return ast::Visibility::Public; }
    return ast::Visibility::None;
}

lexer::Token Parser::peek_at(std::size_t k) const {
    return pos_ + k < tokens_.size() ? tokens_[pos_ + k] : tokens_.back();
}

lexer::TokenType Parser::head_type_after_visibility() const {
    return is_visibility_token(peek().type) ? peek_at(1).type : peek().type;
}

[[noreturn]] void Parser::missing_visibility(const std::string& what, const std::string& name) const {
    throw std::runtime_error("[Veldanava] thiếu phạm vi truy cập cho " + what + " '" + name +
                             "': ghi Genesis_Imperium (private), Celestial_Innheritance (protected) "
                             "hoặc Omniversal_Providence (public) sau 'genesis' và trước khai báo");
}

[[noreturn]] void Parser::unexpected() const {
    lexer::Token t = peek();
    std::string what = t.type == lexer::TokenType::Eof ? std::string("end of file")
                     : t.lexeme.empty()                ? std::string("token")
                                                       : "'" + t.lexeme + "'";
    throw std::runtime_error("unexpected " + what + " at line " + std::to_string(t.line) +
                             ", col " + std::to_string(t.col));
}

bool Parser::match(lexer::TokenType type) {
    if (check(type)) { pos_++; return true; }
    return false;
}

bool Parser::check(lexer::TokenType type) const {
    return peek().type == type;
}

static std::string visibility_var_kind(lexer::TokenType kw);

void Parser::check_permission(const std::string& feature) {
    if (!has_god_mode_) {
        unexpected();
    }
}

bool Parser::god_mode_enabled() const {
    return has_god_mode_;
}

bool Parser::basic_features_enabled() const {
    return has_basic_features_;
}

void Parser::require_god_mode(const std::string& feature) {
    if (!god_mode_enabled()) {
        unexpected();
    }
}

void Parser::require_basic_features(const std::string& feature) {
    if (!basic_features_enabled()) {
        throw std::runtime_error("basic features required");
    }
}

bool Parser::keyword_uses_allowed() const {
    return has_god_mode_;
}

void Parser::consume_genesis_if_present() {
    if (check(lexer::TokenType::Genesis)) {
        advance();
    }
}

bool Parser::structural_keyword_name(lexer::TokenType type, std::string& kw_out) {
    kw_out.clear();
    switch (type) {
        case lexer::TokenType::Let:    kw_out = "establish";    break;
        case lexer::TokenType::Const:  kw_out = "immutable";  break;
        case lexer::TokenType::Var:    kw_out = "vessel_of_creation";    break;
        case lexer::TokenType::If:     kw_out = "verdict";     break;
        case lexer::TokenType::While:  kw_out = "endure";  break;
        case lexer::TokenType::For:    kw_out = "traverse";    break;
        case lexer::TokenType::Return: kw_out = "deliverance"; break;
        case lexer::TokenType::Func:   kw_out = "invoke";   break;
        case lexer::TokenType::Extern: kw_out = "foreign"; break;
        case lexer::TokenType::Class:  kw_out = "genus";  break;
        case lexer::TokenType::Struct: kw_out = "composaggregate"; break;
        case lexer::TokenType::Switch: kw_out = "fate"; break;
        case lexer::TokenType::Match:  kw_out = "recognition"; break;
        default:
            // elif/else/break/continue/case/default là "continuation" của
            // statement cha (if/while/for/switch) — theo quyền của cha.
            // Statement biểu thức do Sanction quản.
            return false;
    }
    return true;
}

bool Parser::structural_keyword_needs_prefix(lexer::TokenType type, std::string& kw_out) {
    if (!structural_keyword_name(type, kw_out)) return false;
    if (is_sovereign_) return false;              // @star_king / genesis;
    if (genesis_keywords_.count(kw_out)) return false;  // Nấc 2: Genesis: block
    return true;                                   // Nấc 1: cần prefix
}

// Lỗi 'xung đột quyền năng': 'sanction' và 'genesis' đứng liền nhau mà không có '->+<-'.
std::string Parser::fused_conflict_message() const {
    int line = tokens_[pos_].line;
    return "[POWER CONFLICT] xung đột quyền năng tại dòng " + std::to_string(line) +
           ": 'sanction' và 'genesis' không được đứng liền nhau. Nối bằng '->+<-': "
           "sanction ->+<- genesis <từ khóa> ...";
}

// 'sanction ->+<- genesis <từ khóa>': cấp phép ngầm đúng câu lệnh kế tiếp (thay cho tiền tố genesis).
void Parser::begin_keyword_license() {
    if (check(lexer::TokenType::SanctionPrefix) && peek_at(1).type == lexer::TokenType::Genesis) {
        throw std::runtime_error(fused_conflict_message());
    }
    if (!(check(lexer::TokenType::SanctionPrefix) && peek_at(1).type == lexer::TokenType::InlineSanction)) return;
    bridge_line_ = peek().line;
    advance();
    advance();
    if (!match(lexer::TokenType::Genesis)) unexpected();
    std::string kw;
    if (!structural_keyword_name(peek().type, kw)) {
        throw std::runtime_error("'sanction ->+<- genesis' trong thân khối chỉ cấp phép cho từ khóa câu lệnh, không phải '" + peek().lexeme + "'");
    }
    kw_license_ = kw;
}

// Từ khóa cấu trúc đứng đầu câu lệnh có cần tiền tố không? Cấp phép 'sanction ->+<- genesis' dùng một lần.
bool Parser::keyword_prefix_missing(std::string& need_kw) {
    if (!structural_keyword_needs_prefix(head_type_after_visibility(), need_kw)) return false;
    if (!kw_license_.empty() && kw_license_ == need_kw) {
        kw_license_.clear();
        return false;
    }
    // Chuỗi cấp ngầm: từ khóa khác cùng dòng với '->+<-' được cấp ngầm (cùng dòng, không lan sang dòng khác).
    if (bridge_line_ >= 0 && peek().line == bridge_line_) return false;
    return true;
}

static bool is_primitive_type_token(const lexer::Token& tok) {
    return tok.type == lexer::TokenType::I32 || tok.type == lexer::TokenType::I64 ||
           tok.type == lexer::TokenType::U32 || tok.type == lexer::TokenType::U64 ||
           tok.type == lexer::TokenType::F32 || tok.type == lexer::TokenType::F64 ||
           tok.type == lexer::TokenType::Bool || tok.type == lexer::TokenType::String ||
           tok.type == lexer::TokenType::Char || tok.type == lexer::TokenType::Void;
}

static bool is_type_name_token(const lexer::Token& tok) {
    return is_primitive_type_token(tok) || tok.type == lexer::TokenType::Ident ||
           tok.type == lexer::TokenType::Ptr || tok.type == lexer::TokenType::Ref ||
           tok.type == lexer::TokenType::BitAnd || tok.type == lexer::TokenType::Mul;
}

static bool is_sanction_keyword(const lexer::Token& tok) {
    return tok.type == lexer::TokenType::Sanction;
}

static bool is_lvalue(const ast::Node* node) {
    if (!node) return false;
    if (node->kind == ast::NodeKind::UnaryExpr) {
        auto* unary = static_cast<const ast::UnaryExprNode*>(node);
        return unary->op == ast::UnaryOp::Deref;
    }
    return node->kind == ast::NodeKind::Identifier ||
           node->kind == ast::NodeKind::MemberExpr ||
           node->kind == ast::NodeKind::IndexExpr;
}

std::unique_ptr<ast::ProgramNode> Parser::parse() {
    auto program = std::make_unique<ast::ProgramNode>();

    while (!check(lexer::TokenType::Eof)) {
        if (match(lexer::TokenType::Semi)) {
            continue;
        }
        if (check(lexer::TokenType::Error)) {
            unexpected();
        }
        if (match(lexer::TokenType::Pre_Descent)) {
            if (match(lexer::TokenType::Primordial_Regalia)) {
                has_god_mode_ = true;
            }
            continue;
        }
        if (match(lexer::TokenType::Beginning_Eden)) {
            if (!has_god_mode_) {
                unexpected();
            }
            has_beginning_eden_ = true;
            has_basic_features_ = true;
            continue;
        }
        // #Beginning_Eden là cổng quyền thứ hai: thiếu nó thì không dùng được gì
        // (Sanction, genesis, toán tử, từ khóa, @star_king, Incorporate...).
        if (!has_beginning_eden_) {
            throw std::runtime_error(
                "[Veldanava] thiếu #Beginning_Eden: viết '#Beginning_Eden' ngay sau "
                "'#Pre_Descent Primordial_Regalia' trước khi dùng Sanction, genesis, toán tử, "
                "từ khóa hay thứ khác");
        }

        if (match(lexer::TokenType::Annotation)) {
            std::string ann = prev().lexeme;
            for (auto& a : program->file_annotations) {
                if (a == ann) {
                    unexpected();
                }
            }
            program->file_annotations.push_back(ann);
            if (ann == "@star_king") {
                if (!has_god_mode_) {
                    unexpected();
                }
                is_sovereign_ = true;
                program->is_sovereign = true;
            }
            continue;
        }

        if (match(lexer::TokenType::Genesis) || match(lexer::TokenType::GenesisBlock)) {
            if (match(lexer::TokenType::Colon)) {
                auto block = parse_genesis_keyword_block();
                if (block) {
                    auto* kw_block = static_cast<ast::GenesisKeywordBlockNode*>(block.get());
                    for (const auto& kw : kw_block->keywords) {
                        genesis_keywords_.insert(kw);
                        program->genesis_keywords.insert(kw);
                    }
                }
                continue;
            }
            if (match(lexer::TokenType::Semi)) {
                is_sovereign_ = true;
                program->is_sovereign = true;
                continue;
            }
            check_permission("genesis");
            auto stmt = genesis_statement();
            if (stmt) program->statements.push_back(std::move(stmt));
            continue;
        }

        if (check(lexer::TokenType::SanctionPrefix) && peek_at(1).type == lexer::TokenType::Genesis) {
            throw std::runtime_error(fused_conflict_message());
        }
        if (check(lexer::TokenType::SanctionPrefix) && peek_at(1).type == lexer::TokenType::InlineSanction) {
            bridge_line_ = peek().line;
            advance();
            advance();
            if (!match(lexer::TokenType::Genesis)) unexpected();
            check_permission("genesis");
            pending_inline_sanction_ = true;
            auto stmt = genesis_statement();
            pending_inline_sanction_ = false;
            if (!stmt || (stmt->kind != ast::NodeKind::FuncDef && stmt->kind != ast::NodeKind::GenesisDecl)) {
                throw std::runtime_error("'sanction ->+<- genesis' chỉ dùng cho invoke, genus hoặc composaggregate");
            }
            program->statements.push_back(std::move(stmt));
            continue;
        }

        if (is_sanction_keyword(peek())) {
            if (match(lexer::TokenType::Sanction)) {
                auto san = parse_sanction();
                if (san) program->statements.push_back(std::move(san));
                continue;
            }
            unexpected();
        }

        if (match(lexer::TokenType::Namespace)) {
            auto ns = parse_namespace();
            if (ns) program->statements.push_back(std::move(ns));
            continue;
        }

        if (match(lexer::TokenType::Incorporate)) {
            auto inc = parse_incorporate();
            if (inc) program->statements.push_back(std::move(inc));
            continue;
        }

        if (!has_god_mode_) {
            unexpected();
        }
        check_permission("top-level");
        std::string need_kw;
        if (structural_keyword_needs_prefix(head_type_after_visibility(), need_kw)) {
            throw std::runtime_error(
                "genesis prefix required for '" + need_kw + "': declare '" + need_kw +
                ";' in a Genesis: block, enable @star_king / genesis;, or write 'genesis " +
                need_kw + " ...'");
        }
        auto stmt = genesis_statement();
        if (stmt) program->statements.push_back(std::move(stmt));
    }

    program->used_visibilities = used_visibilities_;
    program->granted_visibilities = granted_visibilities_;
    program->used_types = used_types_;
    program->granted_types = granted_types_;
    program->all_types_granted = granted_all_types_;
    program->used_var_kinds = used_var_kinds_;
    program->granted_var_kinds = granted_var_kinds_;
    program->ops_granted = granted_ops_;
    return program;
}

std::string Parser::parse_type_name() {
    std::string prefix;
    if (match(lexer::TokenType::Ptr)) {
        prefix = "spatial_link_core_to ";
    } else if (match(lexer::TokenType::Ref)) {
        prefix = "bond ";
    } else if (match(lexer::TokenType::BitAnd)) {
        prefix = "spatial_link_core_to ";
    } else if (match(lexer::TokenType::Mul)) {
        prefix = "spatial_link_core_to ";
    }

    if (!is_type_name_token(peek())) {
        unexpected();
    }
    if (is_primitive_type_token(peek()) && peek().line != bridge_line_) used_types_.push_back(peek().lexeme);
    std::string base = prefix + advance().lexeme;
    // Kiểu generic: Option<T>, Result<T,E>. Tên nội bộ: "Option<T>", "Result<T,E>".
    if (prefix.empty() && (base == "uncertainty" || base == "causality") && match(lexer::TokenType::Lt)) {
        std::string first = parse_type_name();
        if (base == "uncertainty") {
            if (!match(lexer::TokenType::Gt)) unexpected();
            base = "uncertainty<" + first + ">";
        } else {
            if (!match(lexer::TokenType::Comma)) unexpected();
            std::string second = parse_type_name();
            if (!match(lexer::TokenType::Gt)) unexpected();
            base = "causality<" + first + "," + second + ">";
        }
    }
    // Hậu tố mảng: T[] -> array[T] (cùng tên nội bộ mà typechecker dùng).
    while (check(lexer::TokenType::LBracket) && pos_ + 1 < tokens_.size() &&
           tokens_[pos_ + 1].type == lexer::TokenType::RBracket) {
        advance();
        advance();
        base = "array[" + base + "]";
    }
    return base;
}

std::unique_ptr<ast::Node> Parser::genesis_declaration() {
    bool inline_sanc = pending_inline_sanction_;
    pending_inline_sanction_ = false;
    ast::Visibility vis = parse_visibility_opt();
    bool is_extern = match(lexer::TokenType::Extern);
    bool exported = match(lexer::TokenType::Export);
    if (is_extern && !check(lexer::TokenType::Func)) unexpected();
    if (match(lexer::TokenType::Func)) {
        auto func = std::make_unique<ast::FuncDefNode>();
        func->is_exported = exported;
        func->is_extern = is_extern;
        if (!check(lexer::TokenType::Ident)) {
            std::cerr << "genesis_declaration fail: expected Ident after func, got " << (int)peek().type << "\n";
            throw std::runtime_error("genesis_declaration(func): expected ident");
        }
        func->name = advance().lexeme;
        if (vis == ast::Visibility::None) missing_visibility("invoke", func->name);
        func->visibility = vis;
        func->inline_sanctioned = inline_sanc;
        if (check(lexer::TokenType::LParen)) {
            advance();
            while (!check(lexer::TokenType::RParen) && !check(lexer::TokenType::Eof)) {
                if (!check(lexer::TokenType::Ident)) unexpected();
                std::string name = advance().lexeme;
                if (!match(lexer::TokenType::Colon)) unexpected();
                func->params.push_back({name, parse_type_name()});
                if (match(lexer::TokenType::Comma)) continue;
                break;
            }
            if (!match(lexer::TokenType::RParen)) unexpected();
        }
        if (match(lexer::TokenType::RArrow)) {
            func->return_type = parse_type_name();
        }
        if (is_extern) {
            // extern func f(a: i32) -> i32;  — chỉ khai báo, không có thân.
            if (!match(lexer::TokenType::Semi)) unexpected();
            return func;
        }
        if (match(lexer::TokenType::Colon)) {
            if (!check(lexer::TokenType::Indent)) {
                unexpected();
            }
            advance();
            // Thân hàm không phải thân class: field không khai báo được ở đây.
            bool saved_class = in_class_body_;
            in_class_body_ = false;
            func->body = genesis_block_body();
            in_class_body_ = saved_class;
        } else {
            unexpected();
        }
        return func;
    }

    if (match(lexer::TokenType::Class)) {
        auto cls = std::make_unique<ast::GenesisDeclNode>();
        cls->kind = "genus";
        if (!check(lexer::TokenType::Ident)) unexpected();
        cls->name = advance().lexeme;
        if (vis == ast::Visibility::None) missing_visibility("genus", cls->name);
        cls->visibility = vis;
        cls->inline_sanctioned = inline_sanc;
        if (match(lexer::TokenType::Colon)) {
            if (!check(lexer::TokenType::Indent)) {
                unexpected();
            }
            advance();
            bool saved_class = in_class_body_;
            in_class_body_ = true;
            cls->body = genesis_block_body();
            in_class_body_ = saved_class;
        } else {
            unexpected();
        }
        return cls;
    }

    if (match(lexer::TokenType::Struct)) {
        auto st = std::make_unique<ast::GenesisDeclNode>();
        st->kind = "composaggregate";
        if (!check(lexer::TokenType::Ident)) unexpected();
        st->name = advance().lexeme;
        if (vis == ast::Visibility::None) missing_visibility("composaggregate", st->name);
        st->visibility = vis;
        st->inline_sanctioned = inline_sanc;
        if (match(lexer::TokenType::Colon)) {
            if (!check(lexer::TokenType::Indent)) {
                unexpected();
            }
            advance();
            bool saved_class = in_class_body_;
            in_class_body_ = true;
            st->body = genesis_block_body();
            in_class_body_ = saved_class;
        } else {
            unexpected();
        }
        return st;
    }

    if (match(lexer::TokenType::Var)) {
        note_var_kind(lexer::TokenType::Var);
        auto var = std::make_unique<ast::GenesisDeclNode>();
        var->kind = "vessel_of_creation";
        // Cú pháp giống establish/immutable: vessel_of_creation <kiểu> <tên> [= expr];
        if (!is_type_name_token(peek())) unexpected();
        var->return_type = parse_type_name();
        if (!check(lexer::TokenType::Ident)) unexpected();
        var->name = advance().lexeme;
        if (match(lexer::TokenType::Assign)) {
            var->body = expression();
        }
        if (!match(lexer::TokenType::Semi)) unexpected();
        return var;
    }

    if (match(lexer::TokenType::Incorporate)) {
        return parse_incorporate();
    }

    unexpected();
}

std::unique_ptr<ast::Node> Parser::parse_incorporate() {
    auto inc = std::make_unique<ast::IncorporateNode>();
    ast::IncorporateItem item;

    if (check(lexer::TokenType::Ident)) {
        item.module = advance().lexeme;
    } else if (is_type_name_token(peek())) {
        item.module = advance().lexeme;
    } else {
        throw std::runtime_error("parse_incorporate: expected module identifier");
    }

    if (match(lexer::TokenType::Only)) {
        item.mode = ast::IncorporateMode::Selective;
        if (!check(lexer::TokenType::Ident) && !is_type_name_token(peek())) {
            throw std::runtime_error("parse_incorporate: expected symbol after 'only'");
        }
        item.symbols.push_back(advance().lexeme);
        while (match(lexer::TokenType::Comma)) {
            if (!check(lexer::TokenType::Ident) && !is_type_name_token(peek())) {
                throw std::runtime_error("parse_incorporate: expected symbol after ','");
            }
            item.symbols.push_back(advance().lexeme);
        }
    } else {
        item.mode = ast::IncorporateMode::Whole;
    }

    inc->items.push_back(std::move(item));

    if (!match(lexer::TokenType::Semi)) {
        throw std::runtime_error("parse_incorporate: expected ';'");
    }
    return inc;
}

std::unique_ptr<ast::Node> Parser::parse_namespace() {
    check_permission("realm");
    if (!check(lexer::TokenType::Ident) && !is_type_name_token(peek())) throw std::runtime_error("parse_namespace: expected ident");
    auto ns = std::make_unique<ast::NamespaceDeclNode>();
    ns->name = advance().lexeme;
    if (!match(lexer::TokenType::Colon)) throw std::runtime_error("parse_namespace: expected colon");
    if (!check(lexer::TokenType::Indent)) throw std::runtime_error("parse_namespace: expected indent");
    advance();
    while (!check(lexer::TokenType::Dedent) && !check(lexer::TokenType::Eof)) {
        if (match(lexer::TokenType::Semi)) {
            continue;
        }
        auto decl = genesis_declaration();
        ns->body.push_back(std::move(decl));
    }
    while (check(lexer::TokenType::Dedent)) {
        match(lexer::TokenType::Dedent);
    }
    if (!match(lexer::TokenType::Semi)) {
        throw std::runtime_error("parse_namespace: expected semi");
    }
    return ns;
}

std::unique_ptr<ast::Node> Parser::parse_sanction() {
    check_permission("Sanction");
    auto san = std::make_unique<ast::SanctionBlockNode>();

    if (!match(lexer::TokenType::Colon)) {
        if (match(lexer::TokenType::Sanction)) {
            if (!match(lexer::TokenType::Colon)) {
                unexpected();
            }
        } else {
            unexpected();
        }
    }

    if (!check(lexer::TokenType::Indent)) unexpected();
    advance();

    std::vector<std::string> operator_names;
    std::vector<std::string> func_names;

    auto add_unique_sanction_entry = [&](const std::string& name, bool is_call) {
        const auto& existing_names = is_call ? func_names : operator_names;
        for (const auto& existing : existing_names) {
            if (existing == name) {
                unexpected();
            }
        }
        if (is_call) {
            func_names.push_back(name);
        } else {
            operator_names.push_back(name);
        }
    };

    auto parse_flat_entries = [&]() {
        while (!check(lexer::TokenType::Dedent) && !check(lexer::TokenType::Semi) && !check(lexer::TokenType::Eof)) {
            if (check(lexer::TokenType::PrimordialActuation)) {
                advance();
                granted_ops_ = true;
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            if (check(lexer::TokenType::OntologicalDominion)) {
                advance();
                granted_visibilities_.push_back("Genesis_Imperium");
                granted_visibilities_.push_back("Celestial_Innheritance");
                granted_visibilities_.push_back("Omniversal_Providence");
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            if (check(lexer::TokenType::ExistentialArchetype)) {
                advance();
                granted_all_types_ = true;
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            if (check(lexer::TokenType::Let) || check(lexer::TokenType::Const) || check(lexer::TokenType::Var)) {
                granted_var_kinds_.push_back(visibility_var_kind(advance().type));
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            if (is_primitive_type_token(peek())) {
                granted_types_.push_back(advance().lexeme);
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            // Cấp phép phạm vi: Genesis_Imperium; / Celestial_Innheritance; / Omniversal_Providence;
            if (is_visibility_token(peek().type)) {
                std::string vname = visibility_keyword_name(advance().type);
                granted_visibilities_.push_back(vname);
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            // Sanc_invoke / Sanc_genus / Sanc_composaggregate <tên>();  -> cấp phép hàm/class/struct do người dùng khai báo.
            // Bắt buộc dạng có ngoặc, tên và ngoặc viết liền nhau: 'Sanc_invoke point();' (không có 'Sanc_invoke point();').
            if (check(lexer::TokenType::SancInvoke) || check(lexer::TokenType::SancGenus) ||
                check(lexer::TokenType::SancComposaggregate)) {
                std::string kind = peek().type == lexer::TokenType::SancInvoke ? "invoke"
                                 : peek().type == lexer::TokenType::SancGenus ? "genus"
                                 : "composaggregate";
                advance();
                if (!check(lexer::TokenType::Ident)) unexpected();
                std::string dname = advance().lexeme;
                if (!match(lexer::TokenType::LParen)) unexpected();
                if (!match(lexer::TokenType::RParen)) unexpected();
                for (const auto& d : san->decls) {
                    if (d.first == kind && d.second == dname) unexpected();
                }
                san->decls.emplace_back(kind, dname);
                if (!match(lexer::TokenType::Semi)) unexpected();
                continue;
            }
            std::string name;
            if (check(lexer::TokenType::Ident)) {
                name = advance().lexeme;
            } else if (is_type_name_token(peek())) {
                name = advance().lexeme;
            } else if (auto kw = peek().lexeme; !kw.empty() && get_language_keywords().count(kw)) {
                name = kw;
                advance();
            } else {
                throw std::runtime_error("expected identifier in Sanction block");
            }
            if (match(lexer::TokenType::DoubleColon)) {
                if (!check(lexer::TokenType::Ident)) unexpected();
                name += "<->" + advance().lexeme;
            }
            if (get_language_keywords().count(name)) {
                throw std::runtime_error("'" + name + "' is a language keyword, not a builtin operator. Use Genesis: " + name + "; instead");
            }
            if (match(lexer::TokenType::LParen)) {
                if (!match(lexer::TokenType::RParen)) {
                    unexpected();
                }
                add_unique_sanction_entry(name, true);
                san->funcs.push_back(name);
            } else {
                add_unique_sanction_entry(name, false);
                san->operators.push_back(name);
            }
            if (!match(lexer::TokenType::Semi)) {
                unexpected();
            }
        }
    };

    parse_flat_entries();

    while (match(lexer::TokenType::Dedent)) {}
    if (!match(lexer::TokenType::Semi)) unexpected();
    return san;
}

std::unique_ptr<ast::Node> Parser::genesis_statement() {
    std::vector<std::string> pending_annotations;
    while (match(lexer::TokenType::Annotation)) {
        pending_annotations.push_back(prev().lexeme);
    }

    if (is_visibility_token(peek().type)) {
        // Phạm vi đứng sau 'genesis': field trong thân class, hoặc func/genus/composaggregate.
        lexer::TokenType next = peek_at(1).type;
        if (next == lexer::TokenType::Let || next == lexer::TokenType::Const) {
            if (!in_class_body_) unexpected();
            pending_vis_ = parse_visibility_opt();
        } else if (next == lexer::TokenType::Func || next == lexer::TokenType::Extern ||
                   next == lexer::TokenType::Export || next == lexer::TokenType::Class ||
                   next == lexer::TokenType::Struct) {
            return genesis_declaration();
        } else {
            unexpected();
        }
    }

    if (!pending_annotations.empty() && (check(lexer::TokenType::Let) || check(lexer::TokenType::Const))) {
        bool is_dragonoid = false;
        for (const auto& ann : pending_annotations) {
            if (ann == "@star_king") {
                if (!has_god_mode_) {
                    unexpected();
                }
                is_sovereign_ = true;
            } else if (ann == "@dragonoid") {
                if (!has_basic_features_) {
                    unexpected();
                }
                is_dragonoid = true;
            }
        }
        advance();
        lexer::TokenType keyword = prev().type;
        note_var_kind(keyword);  // biến có chú thích vẫn là biến: phải được cấp loại trong Sanction
        auto decl = std::make_unique<ast::VarDeclNode>();
        decl->is_mutable = keyword == lexer::TokenType::Let;
        decl->is_dragonoid = is_dragonoid;
        decl->annotations = pending_annotations;
        if (is_type_name_token(peek())) {
            decl->type = parse_type_name();
            if (!check(lexer::TokenType::Ident)) unexpected();
            decl->name = advance().lexeme;
        } else {
            unexpected();
        }
        if (match(lexer::TokenType::Assign)) {
            decl->initializer = expression();
        }
        if (!match(lexer::TokenType::Semi)) unexpected();
        return decl;
    }

    if (!pending_annotations.empty()) {
        for (const auto& ann : pending_annotations) {
            if (ann == "@star_king") {
                if (!has_god_mode_) {
                    unexpected();
                }
                is_sovereign_ = true;
            } else if (ann == "@dragonoid") {
                if (!has_basic_features_) {
                    unexpected();
                }
            } else {
                if (!match(lexer::TokenType::Semi)) {
                    unexpected();
                }
                return std::make_unique<ast::ExprStmtNode>();
            }
        }
        if (!match(lexer::TokenType::Semi)) {
            unexpected();
        }
        return std::make_unique<ast::ExprStmtNode>();
    }

    if (match(lexer::TokenType::Initialize_Heaven)) {
        if (!is_sovereign_) {
            unexpected();
        }
        if (!has_basic_features_) {
            unexpected();
        }
        if (!match(lexer::TokenType::Semi)) {
            unexpected();
        }
        return std::make_unique<ast::InitializeHeavenStmtNode>();
    }

    if (match(lexer::TokenType::Sanction)) {
        return parse_sanction();
    }

    if (match(lexer::TokenType::Let) || match(lexer::TokenType::Const)) {
        lexer::TokenType keyword = prev().type;
        note_var_kind(keyword);
        auto decl = std::make_unique<ast::VarDeclNode>();
        decl->is_mutable = keyword == lexer::TokenType::Let;
        ast::Visibility vis = pending_vis_;
        pending_vis_ = ast::Visibility::None;
        if (is_type_name_token(peek())) {
            decl->type = parse_type_name();
            if (!check(lexer::TokenType::Ident)) unexpected();
            decl->name = advance().lexeme;
        } else {
            unexpected();
        }
        if (in_class_body_ && vis == ast::Visibility::None) missing_visibility("establish", decl->name);
        if (vis != ast::Visibility::None && !in_class_body_) unexpected();
        decl->visibility = vis;
        if (match(lexer::TokenType::Assign)) {
            decl->initializer = expression();
        }
        if (!match(lexer::TokenType::Semi)) unexpected();
        return decl;
    }

    if (match(lexer::TokenType::If)) {
        require_basic_features("verdict");
        auto ifstmt = std::make_unique<ast::IfStmtNode>();
        if (check(lexer::TokenType::LParen)) {
            unexpected();
        }
        ifstmt->condition = expression();
        if (!match(lexer::TokenType::Colon)) unexpected();
        if (!check(lexer::TokenType::Indent)) unexpected();
        advance();
        ifstmt->then_block = genesis_block_body(true);

        while (check(lexer::TokenType::Elif)) {
            advance();
            auto elif_cond = expression();
            if (!match(lexer::TokenType::Colon)) unexpected();
            if (!check(lexer::TokenType::Indent)) unexpected();
            advance();
            auto elif_body = genesis_block_body(true);
            ifstmt->elif_chain.push_back({std::move(elif_cond), std::move(elif_body)});
        }

        if (match(lexer::TokenType::Else)) {
            if (!match(lexer::TokenType::Colon)) unexpected();
            if (!check(lexer::TokenType::Indent)) unexpected();
            advance();
            ifstmt->else_block = genesis_block_body(true);
        }
        return ifstmt;
    }

    if (match(lexer::TokenType::While)) {
        require_basic_features("endure");
        auto whilestmt = std::make_unique<ast::WhileStmtNode>();
        if (check(lexer::TokenType::LParen)) {
            unexpected();
        }
        whilestmt->condition = expression();
        if (!match(lexer::TokenType::Colon)) unexpected();
        if (!check(lexer::TokenType::Indent)) unexpected();
        advance();
        whilestmt->body = genesis_block_body();
        return whilestmt;
    }

    if (match(lexer::TokenType::For)) {
        require_basic_features("traverse");

        auto forstmt = std::make_unique<ast::ForStmtNode>();
        if (!check(lexer::TokenType::Ident)) unexpected();
        forstmt->iterator = advance().lexeme;
        if (match(lexer::TokenType::In)) {
            forstmt->bound = expression();
        }
        if (!match(lexer::TokenType::Colon)) unexpected();
        if (!check(lexer::TokenType::Indent)) unexpected();
        advance();
        forstmt->body = genesis_block_body();
        return forstmt;
    }
    if (match(lexer::TokenType::Switch)) {
        require_basic_features("fate");
        return parse_switch();
    }
    if (match(lexer::TokenType::Match)) {
        require_basic_features("recognition");
        return parse_recognition();
    }
    if (match(lexer::TokenType::Return)) {
        auto ret = std::make_unique<ast::ReturnStmtNode>();
        ret->value = expression();
        if (!match(lexer::TokenType::Semi)) unexpected();
        return ret;
    }
    if (match(lexer::TokenType::Break)) {
        if (!match(lexer::TokenType::Semi)) unexpected();
        return std::make_unique<ast::BreakStmtNode>();
    }
    if (match(lexer::TokenType::Continue)) {
        if (!match(lexer::TokenType::Semi)) unexpected();
        return std::make_unique<ast::ContinueStmtNode>();
    }
    if (check(lexer::TokenType::Func) || check(lexer::TokenType::Extern)) {
        return genesis_declaration();
    }
    if (check(lexer::TokenType::Class)) {
        return genesis_declaration();
    }
    if (check(lexer::TokenType::Struct)) {
        return genesis_declaration();
    }
    if (check(lexer::TokenType::Var)) {
        return genesis_declaration();
    }
    if (match(lexer::TokenType::Incorporate)) {
        return parse_incorporate();
    }
    auto expr = assignment();
    if (!match(lexer::TokenType::Semi)) unexpected();
    auto stmt = std::make_unique<ast::ExprStmtNode>();
    stmt->expression = std::move(expr);
    return stmt;
}

std::unique_ptr<ast::Node> Parser::genesis_block_body(bool require_semi) {
    auto block = std::make_unique<ast::BlockNode>();
    while (!check(lexer::TokenType::Dedent) && !check(lexer::TokenType::Eof)) {
        if (check(lexer::TokenType::Sanction)) {
            auto stmt = genesis_statement();
            if (stmt) block->statements.push_back(std::move(stmt));
            continue;
        }

        if (check(lexer::TokenType::Genesis)) {
            advance();
            auto stmt = genesis_statement();
            if (stmt) block->statements.push_back(std::move(stmt));
            continue;
        }

        // ENFORCE thiết kế Genesis: statement trần chỉ hợp lệ khi keyword
        // được cấp trong Genesis: block hoặc đang ở chế độ sovereign.
        begin_keyword_license();
        std::string need_kw;
        if (keyword_prefix_missing(need_kw)) {
            throw std::runtime_error(
                "genesis prefix required for '" + need_kw + "': declare '" + need_kw +
                ";' in a Genesis: block, enable @star_king / genesis;, or write 'genesis " +
                need_kw + " ...'");
        }

        auto stmt = genesis_statement();
        if (stmt) block->statements.push_back(std::move(stmt));
    }

    while (check(lexer::TokenType::Dedent)) {
        match(lexer::TokenType::Dedent);
    }
    if (require_semi) {
        // Nhánh verdict/elif/otherwise: mỗi nhánh phải đóng bằng ';' đúng mức thụt của tiêu đề.
        if (!match(lexer::TokenType::Semi)) {
            throw std::runtime_error(
                "missing ';' to close this verdict branch: every verdict/elif/otherwise branch "
                "must end with ';' at the same indentation as its header");
        }
        return block;
    }
    if (check(lexer::TokenType::Semi)) {
        match(lexer::TokenType::Semi);
    } else if (check(lexer::TokenType::Elif) || check(lexer::TokenType::Else)) {
    } else if (!check(lexer::TokenType::Eof)) {
        unexpected();
    }
    return block;
}

std::unique_ptr<ast::Node> Parser::parse_genesis_keyword_block() {
    check_permission("genesis: block");
    auto block = std::make_unique<ast::GenesisKeywordBlockNode>();

    if (!check(lexer::TokenType::Indent)) unexpected();
    advance();

    while (!check(lexer::TokenType::Dedent) && !check(lexer::TokenType::Semi) && !check(lexer::TokenType::Eof)) {
        std::string name;
        if (check(lexer::TokenType::Ident)) {
            name = advance().lexeme;
        } else {
            name = peek().lexeme;
            if (name.empty()) {
                unexpected();
            }
            advance();
        }
        block->keywords.push_back(name);
        if (get_builtin_operators().count(name)) {
            throw std::runtime_error("'" + name + "()' is a builtin operator, not a language keyword. Use Sanction: " + name + "(); instead");
        }
        if (!get_language_keywords().count(name)) {
            throw std::runtime_error("'" + name + "' is not a recognized language keyword");
        }
        if (!match(lexer::TokenType::Semi)) {
            unexpected();
        }
    }

    while (match(lexer::TokenType::Dedent)) {}
    if (!match(lexer::TokenType::Semi)) unexpected();
    return block;
}

std::unique_ptr<ast::Node> Parser::expression() { return assignment(); }

std::unique_ptr<ast::Node> Parser::assignment() {
    auto left = or_expr();
    if (left && is_lvalue(left.get())) {
        if (match(lexer::TokenType::Assign)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::Assign;
            bin->left = std::move(left);
            bin->right = assignment();
            return bin;
        }
        if (match(lexer::TokenType::AddAssign)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::AddAssign;
            bin->left = std::move(left);
            bin->right = assignment();
            return bin;
        }
        if (match(lexer::TokenType::SubAssign)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::SubAssign;
            bin->left = std::move(left);
            bin->right = assignment();
            return bin;
        }
        if (match(lexer::TokenType::MulAssign)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::MulAssign;
            bin->left = std::move(left);
            bin->right = assignment();
            return bin;
        }
        if (match(lexer::TokenType::DivAssign)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::DivAssign;
            bin->left = std::move(left);
            bin->right = assignment();
            return bin;
        }
        if (match(lexer::TokenType::ModAssign)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::ModAssign;
            bin->left = std::move(left);
            bin->right = assignment();
            return bin;
        }
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::or_expr() {
    auto left = and_expr();
    while (match(lexer::TokenType::OrKw)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        bin->op = ast::BinaryOp::Or;
        bin->left = std::move(left);
        bin->right = and_expr();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::and_expr() {
    auto left = bitwise_or_expr();
    while (match(lexer::TokenType::AndKw)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        bin->op = ast::BinaryOp::And;
        bin->left = std::move(left);
        bin->right = bitwise_or_expr();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::bitwise_or_expr() {
    auto left = bitwise_xor_expr();
    while (match(lexer::TokenType::BitOr)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        bin->op = ast::BinaryOp::BitOr;
        bin->left = std::move(left);
        bin->right = bitwise_xor_expr();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::bitwise_xor_expr() {
    auto left = bitwise_and_expr();
    while (match(lexer::TokenType::BitXor)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        bin->op = ast::BinaryOp::BitXor;
        bin->left = std::move(left);
        bin->right = bitwise_and_expr();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::bitwise_and_expr() {
    auto left = shift_expr();
    while (match(lexer::TokenType::BitAnd)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        bin->op = ast::BinaryOp::BitAnd;
        bin->left = std::move(left);
        bin->right = shift_expr();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::shift_expr() {
    auto left = comparison();
    while (true) {
        if (match(lexer::TokenType::Shl)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::Shl;
            bin->left = std::move(left);
            bin->right = comparison();
            left = std::move(bin);
        } else if (match(lexer::TokenType::Shr)) {
            auto bin = std::make_unique<ast::BinaryExprNode>();
            bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
            bin->op = ast::BinaryOp::Shr;
            bin->left = std::move(left);
            bin->right = comparison();
            left = std::move(bin);
        } else {
            break;
        }
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::comparison() {
    auto left = term();
    while (match(lexer::TokenType::Lt) || match(lexer::TokenType::Gt) || match(lexer::TokenType::Le) ||
           match(lexer::TokenType::Ge) || match(lexer::TokenType::Eq) || match(lexer::TokenType::Ne)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        lexer::TokenType t = prev().type;
        if (t == lexer::TokenType::Lt) bin->op = ast::BinaryOp::Lt;
        else if (t == lexer::TokenType::Gt) bin->op = ast::BinaryOp::Gt;
        else if (t == lexer::TokenType::Le) bin->op = ast::BinaryOp::Le;
        else if (t == lexer::TokenType::Ge) bin->op = ast::BinaryOp::Ge;
        else if (t == lexer::TokenType::Eq) bin->op = ast::BinaryOp::Eq;
        else bin->op = ast::BinaryOp::Ne;
        bin->left = std::move(left);
        bin->right = term();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::term() {
    auto left = factor();
    while (match(lexer::TokenType::Add) || match(lexer::TokenType::Sub)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        bin->op = prev().type == lexer::TokenType::Add ? ast::BinaryOp::Add : ast::BinaryOp::Sub;
        bin->left = std::move(left);
        bin->right = factor();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::factor() {
    auto left = unary();
    while (match(lexer::TokenType::Mul) || match(lexer::TokenType::Div) || match(lexer::TokenType::Mod)) {
        auto bin = std::make_unique<ast::BinaryExprNode>();
        bin->bridged = (tokens_[pos_ > 0 ? pos_ - 1 : 0].line == bridge_line_);
        if (prev().type == lexer::TokenType::Mul) bin->op = ast::BinaryOp::Mul;
        else if (prev().type == lexer::TokenType::Div) bin->op = ast::BinaryOp::Div;
        else bin->op = ast::BinaryOp::Mod;
        bin->left = std::move(left);
        bin->right = unary();
        left = std::move(bin);
    }
    return left;
}

std::unique_ptr<ast::Node> Parser::unary() {
    if (match(lexer::TokenType::Sub)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Neg;
        un->operand = unary();
        return un;
    }
    if (match(lexer::TokenType::NotKw)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Not;
        un->operand = unary();
        return un;
    }
    if (match(lexer::TokenType::BitNot)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::BitNot;
        un->operand = unary();
        return un;
    }
    if (match(lexer::TokenType::BitAnd)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::AddressOf;
        un->operand = unary();
        return un;
    }
    if (match(lexer::TokenType::Mul)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Deref;
        un->operand = unary();
        return un;
    }
    if (match(lexer::TokenType::Inc)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Inc;
        un->operand = unary();
        return un;
    }
    if (match(lexer::TokenType::Dec)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Dec;
        un->operand = unary();
        return un;
    }
    return postfix(primary());
}

std::unique_ptr<ast::Node> Parser::primary() {
    if (match(lexer::TokenType::IntLit)) {
        auto lit = std::make_unique<ast::LiteralNode>();
        lit->kind = ast::LiteralKind::Int;
        lit->value = prev().lexeme;
        return lit;
    }
    if (match(lexer::TokenType::FloatLit)) {
        auto lit = std::make_unique<ast::LiteralNode>();
        lit->kind = ast::LiteralKind::Float;
        lit->value = prev().lexeme;
        return lit;
    }
    if (match(lexer::TokenType::BoolLit)) {
        auto lit = std::make_unique<ast::LiteralNode>();
        lit->kind = ast::LiteralKind::Bool;
        lit->value = prev().lexeme;
        return lit;
    }
    if (match(lexer::TokenType::LBracket)) {
        auto arr = std::make_unique<ast::ArrayLitNode>();
        while (!check(lexer::TokenType::RBracket) && !check(lexer::TokenType::Eof)) {
            arr->elements.push_back(expression());
            if (match(lexer::TokenType::Comma)) continue;
            break;
        }
        if (!match(lexer::TokenType::RBracket)) unexpected();
        return arr;
    }
    if (match(lexer::TokenType::CharLit)) {
        auto lit = std::make_unique<ast::LiteralNode>();
        lit->kind = ast::LiteralKind::Char;
        lit->value = prev().lexeme;
        return lit;
    }
    if (match(lexer::TokenType::StringLit)) {
        auto lit = std::make_unique<ast::LiteralNode>();
        lit->kind = ast::LiteralKind::String;
        lit->value = prev().lexeme;
        return lit;
    }
    if (match(lexer::TokenType::FStringLit)) {
        return parse_fstring();
    }
    if (match(lexer::TokenType::LParen)) {
        auto expr = expression();
        if (!match(lexer::TokenType::RParen)) unexpected();
        return expr;
    }
    if (is_type_name_token(peek())) {
        auto id = std::make_unique<ast::IdentifierNode>();
        if (is_primitive_type_token(peek()) && peek().line != bridge_line_) used_types_.push_back(peek().lexeme);
        id->name = advance().lexeme;
        if (match(lexer::TokenType::LParen)) {
            auto call = std::make_unique<ast::FuncCallNode>();
            call->name = id->name;
            call->args = parse_call_args();
            return postfix(std::move(call));
        }
        return postfix(std::move(id));
    }
    unexpected();
}

std::unique_ptr<ast::Node> Parser::postfix(std::unique_ptr<ast::Node> expr) {
    while (match(lexer::TokenType::Dot) || match(lexer::TokenType::DoubleColon)) {
        bool is_qualified = prev().type == lexer::TokenType::DoubleColon;
        if (!is_type_name_token(peek())) unexpected();
        std::string name = advance().lexeme;
        if (match(lexer::TokenType::LParen)) {
            auto call = std::make_unique<ast::FuncCallNode>();
            call->name = name;
            call->receiver = std::move(expr);
            call->args = parse_call_args();
            expr = std::move(call);
        } else {
            auto member = std::make_unique<ast::MemberExprNode>();
            member->object = std::move(expr);
            member->field = name;
            expr = std::move(member);
        }
        if (is_qualified && expr->kind == ast::NodeKind::FuncCall) {
            auto* call = static_cast<ast::FuncCallNode*>(expr.get());
            call->qualified_name = call->receiver->kind == ast::NodeKind::Identifier
                ? static_cast<ast::IdentifierNode*>(call->receiver.get())->name + "<->" + call->name
                : call->name;
        }
    }
    while (match(lexer::TokenType::LBracket)) {
        auto index = std::make_unique<ast::IndexExprNode>();
        index->object = std::move(expr);
        index->index = expression();
        if (!match(lexer::TokenType::RBracket)) unexpected();
        expr = std::move(index);
    }
    if (match(lexer::TokenType::Inc)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Inc;
        un->operand = std::move(expr);
        return un;
    }
    if (match(lexer::TokenType::Dec)) {
        auto un = std::make_unique<ast::UnaryExprNode>();
        un->op = ast::UnaryOp::Dec;
        un->operand = std::move(expr);
        return un;
    }
    return expr;
}

std::unique_ptr<ast::Node> Parser::parse_fstring() {
    std::string content = prev().lexeme;
    auto call = std::make_unique<ast::FuncCallNode>();
    call->name = "rune_fusion";

    size_t i = 0;
    while (i < content.size()) {
        size_t brace = content.find('{', i);
        if (brace == std::string::npos) {
            auto lit = std::make_unique<ast::LiteralNode>();
            lit->kind = ast::LiteralKind::String;
            lit->value = content.substr(i);
            call->args.push_back(std::move(lit));
            break;
        }

        if (brace > i) {
            auto lit = std::make_unique<ast::LiteralNode>();
            lit->kind = ast::LiteralKind::String;
            lit->value = content.substr(i, brace - i);
            call->args.push_back(std::move(lit));
        }

        int depth = 1;
        size_t end = brace + 1;
        while (end < content.size() && depth > 0) {
            if (content[end] == '{') depth++;
            else if (content[end] == '}') depth--;
            end++;
        }
        if (depth != 0) {
            unexpected();
        }

        std::string expr_str = content.substr(brace + 1, end - brace - 2);
        auto tokens = lexer::tokenize(expr_str);
        Parser sub_parser(tokens);
        auto expr = sub_parser.expression();
        call->args.push_back(std::move(expr));

        i = end;
    }

    return call;
}

std::vector<std::unique_ptr<ast::Node>> Parser::parse_call_args() {
    std::vector<std::unique_ptr<ast::Node>> args;
    while (!check(lexer::TokenType::RParen) && !check(lexer::TokenType::Eof)) {
        args.push_back(expression());
        if (match(lexer::TokenType::Comma)) continue;
        break;
    }
    if (!match(lexer::TokenType::RParen)) unexpected();
    return args;
}

static std::string operator_sanction_name(ast::BinaryOp op) {
    switch (op) {
        case ast::BinaryOp::Add: return "unification";
        case ast::BinaryOp::Sub: return "separation";
        case ast::BinaryOp::Mul: return "amplification";
        case ast::BinaryOp::Div: return "fragmentation";
        case ast::BinaryOp::Mod: return "modulusesidue";
        case ast::BinaryOp::BitAnd: return "metatron_and";
        case ast::BinaryOp::BitOr: return "uriel_or";
        case ast::BinaryOp::BitXor: return "sariel_xor";
        case ast::BinaryOp::Shl: return "celestial_shift";
        case ast::BinaryOp::Shr: return "inverse_shift";
        case ast::BinaryOp::AddAssign: return "unification";
        case ast::BinaryOp::SubAssign: return "separation";
        case ast::BinaryOp::MulAssign: return "amplification";
        case ast::BinaryOp::DivAssign: return "fragmentation";
        case ast::BinaryOp::ModAssign: return "modulusesidue";
        default: return "";
    }
}

static bool is_enum_builtin_name(const std::string& name) {
    return name == "existent" || name == "void" || name == "has_essence" || name == "is_void" ||
           name == "unseal" || name == "fallback_extract" || name == "fulfilled" || name == "breached" ||
           name == "is_sanctioned" || name == "is_breached" || name == "unseal_virtue" || name == "unseal_error";
}

static bool is_builtin_function(const std::string& name) {
    return name == "revelation" || name == "domain_span" || name == "akashic_record" || name == "rune_fusion" ||
           name == "genesis_memory" || name == "manifest" || name == "cardinality" || name == "cataclysm_of_fatality" ||
           name == "akashic_read" || name == "akashic_write" || name == "spatial_measure" ||
           is_enum_builtin_name(name);
}

struct SanctionContext {
    std::unordered_set<std::string> operators;
    bool ops_all = false;                            // Primordial_Actuation: mọi toán tử được cấp phép
    std::unordered_set<std::string> funcs;           // name(); : hàm dựng sẵn, hàm module (revelation<->read_archive), ...
    std::unordered_set<std::string> user_invoke;     // Sanc_invoke: hàm/phương thức do người dùng khai báo
    std::unordered_set<std::string> user_genus;      // Sanc_genus: class
    std::unordered_set<std::string> user_struct;     // Sanc_composaggregate: struct
};

static void collect_sanctions(ast::Node* node, SanctionContext& ctx) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::Program: {
            auto* program = static_cast<ast::ProgramNode*>(node);
            for (auto& stmt : program->statements) collect_sanctions(stmt.get(), ctx);
            break;
        }
        case ast::NodeKind::Block: {
            auto* block = static_cast<ast::BlockNode*>(node);
            for (auto& stmt : block->statements) collect_sanctions(stmt.get(), ctx);
            break;
        }
        case ast::NodeKind::SanctionBlock: {
            auto* sanction = static_cast<ast::SanctionBlockNode*>(node);
            for (const auto& op : sanction->operators) ctx.operators.insert(op);
            for (const auto& fn : sanction->funcs) ctx.funcs.insert(fn);
            for (const auto& cls : sanction->oop) ctx.funcs.insert(cls);
            for (const auto& d : sanction->decls) {
                if (d.first == "invoke") ctx.user_invoke.insert(d.second);
                else if (d.first == "genus") ctx.user_genus.insert(d.second);
                else if (d.first == "composaggregate") ctx.user_struct.insert(d.second);
            }
            break;
        }
        case ast::NodeKind::IfStmt: {
            auto* stmt = static_cast<ast::IfStmtNode*>(node);
            collect_sanctions(stmt->condition.get(), ctx);
            collect_sanctions(stmt->then_block.get(), ctx);
            for (auto& [cond, body] : stmt->elif_chain) {
                collect_sanctions(cond.get(), ctx);
                collect_sanctions(body.get(), ctx);
            }
            collect_sanctions(stmt->else_block.get(), ctx);
            break;
        }
        case ast::NodeKind::WhileStmt:
            collect_sanctions(static_cast<ast::WhileStmtNode*>(node)->condition.get(), ctx);
            collect_sanctions(static_cast<ast::WhileStmtNode*>(node)->body.get(), ctx);
            break;
        case ast::NodeKind::ForStmt:
            collect_sanctions(static_cast<ast::ForStmtNode*>(node)->bound.get(), ctx);
            collect_sanctions(static_cast<ast::ForStmtNode*>(node)->body.get(), ctx);
            break;
        case ast::NodeKind::SwitchStmt: {
            auto* sw = static_cast<ast::SwitchStmtNode*>(node);
            collect_sanctions(sw->condition.get(), ctx);
            for (auto& sw_case : sw->cases) {
                if (sw_case.pattern) collect_sanctions(sw_case.pattern.get(), ctx);
                collect_sanctions(sw_case.body.get(), ctx);
            }
            break;
        }
        case ast::NodeKind::FuncDef: {
            auto* f = static_cast<ast::FuncDefNode*>(node);
            break;
        }
        case ast::NodeKind::GenesisDecl: {
            auto* g = static_cast<ast::GenesisDeclNode*>(node);
            collect_sanctions(g->body.get(), ctx);
            break;
        }
        default:
            break;
    }
}

// Tên gọi được cấp phép: có trong name(); hoặc được Sanc_* khai báo.
static bool call_is_sanctioned(const std::string& name, const SanctionContext& ctx) {
    return ctx.funcs.count(name) || ctx.user_invoke.count(name) ||
           ctx.user_genus.count(name) || ctx.user_struct.count(name);
}

// Mọi hàm/class/struct do người dùng khai báo phải có Sanc_* tương ứng (trừ main).
static void check_declarations(ast::Node* node, const SanctionContext& ctx, const std::string& prefix) {
    if (!node) return;
    switch (node->kind) {
        // Hàm/class lồng trong if, while, for, switch cũng phải được cấp phép (cùng quy tắc như ở cấp chương trình).
        case ast::NodeKind::IfStmt: {
            auto* stmt = static_cast<ast::IfStmtNode*>(node);
            check_declarations(stmt->then_block.get(), ctx, prefix);
            for (auto& [cond, body] : stmt->elif_chain) {
                check_declarations(body.get(), ctx, prefix);
            }
            check_declarations(stmt->else_block.get(), ctx, prefix);
            break;
        }
        case ast::NodeKind::WhileStmt:
            check_declarations(static_cast<ast::WhileStmtNode*>(node)->body.get(), ctx, prefix);
            break;
        case ast::NodeKind::ForStmt:
            check_declarations(static_cast<ast::ForStmtNode*>(node)->body.get(), ctx, prefix);
            break;
        case ast::NodeKind::SwitchStmt: {
            auto* sw = static_cast<ast::SwitchStmtNode*>(node);
            for (auto& sw_case : sw->cases) check_declarations(sw_case.body.get(), ctx, prefix);
            break;
        }
        case ast::NodeKind::Program: {
            auto* program = static_cast<ast::ProgramNode*>(node);
            for (auto& stmt : program->statements) check_declarations(stmt.get(), ctx, prefix);
            break;
        }
        case ast::NodeKind::Block: {
            auto* block = static_cast<ast::BlockNode*>(node);
            for (auto& stmt : block->statements) check_declarations(stmt.get(), ctx, prefix);
            break;
        }
        case ast::NodeKind::FuncDef: {
            auto* f = static_cast<ast::FuncDefNode*>(node);
            std::string full = prefix + f->name;
            if (full != "main" && !ctx.user_invoke.count(full)) {
                throw std::runtime_error("function '" + full + "' is declared but not sanctioned; add 'Sanc_invoke " + full + "();' to Sanction:");
            }
            check_declarations(f->body.get(), ctx, prefix);
            break;
        }
        case ast::NodeKind::GenesisDecl: {
            auto* g = static_cast<ast::GenesisDeclNode*>(node);
            if (g->kind == "genus" && !ctx.user_genus.count(prefix + g->name)) {
                throw std::runtime_error("class '" + prefix + g->name + "' is declared but not sanctioned; add 'Sanc_genus " + prefix + g->name + "();' to Sanction:");
            }
            if (g->kind == "composaggregate" && !ctx.user_struct.count(prefix + g->name)) {
                throw std::runtime_error("struct '" + prefix + g->name + "' is declared but not sanctioned; add 'Sanc_composaggregate " + prefix + g->name + "();' to Sanction:");
            }
            check_declarations(g->body.get(), ctx, prefix);
            break;
        }
        case ast::NodeKind::NamespaceDecl: {
            auto* ns = static_cast<ast::NamespaceDeclNode*>(node);
            for (auto& item : ns->body) check_declarations(item.get(), ctx, ns->name + "<->");
            break;
        }
        case ast::NodeKind::ExportDecl: {
            auto* ex = static_cast<ast::ExportDeclNode*>(node);
            check_declarations(ex->declaration.get(), ctx, prefix);
            break;
        }
        default:
            break;
    }
}

static void validate_expression(ast::Node* node, const SanctionContext& ctx) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::BinaryExpr: {
            auto* expr = static_cast<ast::BinaryExprNode*>(node);
            validate_expression(expr->left.get(), ctx);
            validate_expression(expr->right.get(), ctx);
            std::string sanction = operator_sanction_name(expr->op);
            if (!sanction.empty() && !ctx.ops_all && !static_cast<ast::BinaryExprNode*>(node)->bridged &&
                ctx.operators.find(sanction) == ctx.operators.end()) {
                throw std::runtime_error("operator '" + sanction + "' is not sanctioned; add 'Sanction: " + sanction + ";'");
            }
            break;
        }
        case ast::NodeKind::UnaryExpr:
            validate_expression(static_cast<ast::UnaryExprNode*>(node)->operand.get(), ctx);
            break;
        case ast::NodeKind::MemberExpr:
            validate_expression(static_cast<ast::MemberExprNode*>(node)->object.get(), ctx);
            break;
        case ast::NodeKind::IndexExpr: {
            auto* ix = static_cast<ast::IndexExprNode*>(node);
            validate_expression(ix->object.get(), ctx);
            validate_expression(ix->index.get(), ctx);
            break;
        }
        case ast::NodeKind::ArrayLit:
            for (auto& el : static_cast<ast::ArrayLitNode*>(node)->elements) validate_expression(el.get(), ctx);
            break;
        case ast::NodeKind::FuncCall: {
            auto* call = static_cast<ast::FuncCallNode*>(node);
            validate_expression(call->receiver.get(), ctx);
            std::string effective_name = call->name;
            if (!call->qualified_name.empty()) {
                effective_name = call->qualified_name;
            }
            if (!is_builtin_function(call->name) && !call_is_sanctioned(effective_name, ctx)) {
                throw std::runtime_error("function '" + effective_name + "' is not sanctioned; add 'Sanc_invoke " +
                                         effective_name + "();' to Sanction:");
            }
            for (auto& arg : call->args) validate_expression(arg.get(), ctx);
            break;
        }
        default:
            break;
    }
}

// Câu lệnh: duyệt cả thân hàm, khối genus/struct, namespace. Nút không phải câu lệnh được chuyển cho validate_expression.
static void validate_statement(ast::Node* node, const SanctionContext& ctx) {
    if (!node) return;
    switch (node->kind) {
        case ast::NodeKind::Program: {
            auto* program = static_cast<ast::ProgramNode*>(node);
            for (auto& stmt : program->statements) validate_statement(stmt.get(), ctx);
            break;
        }
        case ast::NodeKind::Block: {
            auto* block = static_cast<ast::BlockNode*>(node);
            for (auto& stmt : block->statements) validate_statement(stmt.get(), ctx);
            break;
        }
        case ast::NodeKind::FuncDef:
            validate_statement(static_cast<ast::FuncDefNode*>(node)->body.get(), ctx);
            break;
        case ast::NodeKind::VarDecl:
            validate_expression(static_cast<ast::VarDeclNode*>(node)->initializer.get(), ctx);
            break;
        case ast::NodeKind::ReturnStmt:
            validate_expression(static_cast<ast::ReturnStmtNode*>(node)->value.get(), ctx);
            break;
        case ast::NodeKind::IfStmt: {
            auto* stmt = static_cast<ast::IfStmtNode*>(node);
            validate_expression(stmt->condition.get(), ctx);
            validate_statement(stmt->then_block.get(), ctx);
            for (auto& [cond, body] : stmt->elif_chain) {
                validate_expression(cond.get(), ctx);
                validate_statement(body.get(), ctx);
            }
            validate_statement(stmt->else_block.get(), ctx);
            break;
        }
        case ast::NodeKind::WhileStmt: {
            auto* stmt = static_cast<ast::WhileStmtNode*>(node);
            validate_expression(stmt->condition.get(), ctx);
            validate_statement(stmt->body.get(), ctx);
            break;
        }
        case ast::NodeKind::ForStmt: {
            auto* stmt = static_cast<ast::ForStmtNode*>(node);
            validate_expression(stmt->bound.get(), ctx);
            validate_statement(stmt->body.get(), ctx);
            break;
        }
        case ast::NodeKind::SwitchStmt: {
            auto* sw = static_cast<ast::SwitchStmtNode*>(node);
            validate_expression(sw->condition.get(), ctx);
            for (auto& sw_case : sw->cases) {
                if (sw_case.pattern) validate_expression(sw_case.pattern.get(), ctx);
                validate_statement(sw_case.body.get(), ctx);
            }
            break;
        }
        case ast::NodeKind::ExprStmt:
            validate_statement(static_cast<ast::ExprStmtNode*>(node)->expression.get(), ctx);
            break;
        case ast::NodeKind::GenesisDecl:
            validate_statement(static_cast<ast::GenesisDeclNode*>(node)->body.get(), ctx);
            break;
        case ast::NodeKind::NamespaceDecl:
            for (auto& item : static_cast<ast::NamespaceDeclNode*>(node)->body) validate_statement(item.get(), ctx);
            break;
        case ast::NodeKind::ExportDecl:
            validate_statement(static_cast<ast::ExportDeclNode*>(node)->declaration.get(), ctx);
            break;
        case ast::NodeKind::InitializeHeavenStmt:
        case ast::NodeKind::BreakStmt:
        case ast::NodeKind::ContinueStmt:
        case ast::NodeKind::IncorporateStmt:
        case ast::NodeKind::SanctionBlock:
        case ast::NodeKind::GenesisKeywordBlock:
            break;
        default:
            // Biểu thức (Identifier, Literal, FuncCall, BinaryExpr, ...).
            validate_expression(node, ctx);
            break;
    }
}

void Parser::note_var_kind(lexer::TokenType kw) {
    // Loại biến luôn phải được liệt kê trong Sanction, kể cả trên dòng '->+<-' (không cấp ngầm).
    used_var_kinds_.push_back(visibility_var_kind(kw));
}

std::string visibility_var_kind(lexer::TokenType kw) {
    switch (kw) {
        case lexer::TokenType::Let: return "establish";
        case lexer::TokenType::Const: return "immutable";
        case lexer::TokenType::Var: return "vessel_of_creation";
        default: return "";
    }
}

void check_var_kinds(ast::ProgramNode* program) {
    for (const auto& k : program->used_var_kinds) {
        if (std::find(program->granted_var_kinds.begin(), program->granted_var_kinds.end(), k) == program->granted_var_kinds.end()) {
            throw std::runtime_error("loại biến '" + k + "' chưa được cấp phép: thêm '" + k + ";' vào Sanction:");
        }
    }
}

void check_licenses(ast::ProgramNode* program) {
    for (const auto& v : program->used_visibilities) {
        if (std::find(program->granted_visibilities.begin(), program->granted_visibilities.end(), v) == program->granted_visibilities.end()) {
            throw std::runtime_error("phạm vi '" + v + "' chưa được cấp phép: thêm '" + v + ";' vào Sanction:");
        }
    }
    if (!program->all_types_granted) {
        for (const auto& t : program->used_types) {
            if (std::find(program->granted_types.begin(), program->granted_types.end(), t) == program->granted_types.end()) {
                throw std::runtime_error("kiểu '" + t + "' chưa được cấp phép: thêm 'Existential_Archetype;' hoặc '" + t + ";' vào Sanction:");
            }
        }
    }
}

void validate_sanctions(ast::ProgramNode* program) {
    check_licenses(program);
    check_var_kinds(program);
    SanctionContext ctx;
    collect_sanctions(program, ctx);
    ctx.ops_all = program->ops_granted;
    check_declarations(program, ctx, "");
    validate_statement(program, ctx);
}

std::unique_ptr<ast::Node> Parser::parse_switch() {
    check_permission("fate");
    auto sw = std::make_unique<ast::SwitchStmtNode>();
    sw->condition = expression();
    if (!match(lexer::TokenType::Colon)) unexpected();
    if (!check(lexer::TokenType::Indent)) unexpected();
    advance();

    while (true) {
        // A Dedent after a case body either separates clauses (followed by
        // another case/default at the same level) or closes the whole switch.
        // Peek past it to decide instead of exiting after the first case.
        if (check(lexer::TokenType::Dedent)) {
            size_t save = pos_;
            advance();
            if (check(lexer::TokenType::Case) || check(lexer::TokenType::Default)) {
                continue;
            }
            pos_ = save;
            break;
        }
        if (check(lexer::TokenType::Eof)) break;
        if (match(lexer::TokenType::Default)) {
            if (!match(lexer::TokenType::Colon)) unexpected();
            if (!check(lexer::TokenType::Indent)) unexpected();
            advance();
            auto sw_case = std::make_unique<ast::SwitchStmtNode::CaseClause>();
            sw_case->is_default = true;
            sw_case->body = parse_case_body();
            sw->cases.push_back(std::move(*sw_case));
            continue;
        }
        if (match(lexer::TokenType::Case)) {
            auto pattern = expression();
            if (!match(lexer::TokenType::Colon)) unexpected();
            if (!check(lexer::TokenType::Indent)) unexpected();
            advance();
            auto sw_case = std::make_unique<ast::SwitchStmtNode::CaseClause>();
            sw_case->pattern = std::move(pattern);
            sw_case->body = parse_case_body();
            sw->cases.push_back(std::move(*sw_case));
            continue;
        }
        unexpected();
    }

    while (check(lexer::TokenType::Dedent)) {
        match(lexer::TokenType::Dedent);
    }
    if (!match(lexer::TokenType::Semi)) unexpected();
    return sw;
}

std::unique_ptr<ast::Node> Parser::parse_case_body() {
    // Thân fate/recognition: tiền tố genesis là TÙY CHỌN. Keyword cấu trúc vẫn phải
    // được khai báo trong Genesis: block (hoặc @star_king), giống thân verdict.
    auto block = std::make_unique<ast::BlockNode>();
    while (!check(lexer::TokenType::Dedent) && !check(lexer::TokenType::Eof) &&
           !check(lexer::TokenType::Case) && !check(lexer::TokenType::Default)) {
        match(lexer::TokenType::Genesis);
        begin_keyword_license();
        std::string need_kw;
        if (keyword_prefix_missing(need_kw)) {
            throw std::runtime_error(
                "genesis prefix required for '" + need_kw + "': declare '" + need_kw +
                ";' in a Genesis: block, enable @star_king / genesis;, or write 'genesis " +
                need_kw + " ...'");
        }
        auto stmt = genesis_statement();
        if (stmt) block->statements.push_back(std::move(stmt));
    }
    // Mỗi nhánh phải đóng bằng ';' đặt đúng mức thụt của tiêu đề nhánh
    // (giống mọi block khác). Thiếu ';' là lỗi cú pháp.
    if (!check(lexer::TokenType::Dedent)) unexpected();
    advance();
    if (!match(lexer::TokenType::Semi)) {
        throw std::runtime_error(
            "missing ';' to close this fate/recognition branch: every branch must end with ';' "
            "at the same indentation as its header");
    }
    return block;
}

std::unique_ptr<ast::Node> Parser::parse_recognition() {
    check_permission("recognition");
    auto sw = std::make_unique<ast::SwitchStmtNode>();
    sw->is_recognition = true;
    sw->condition = expression();
    if (!match(lexer::TokenType::Colon)) unexpected();
    if (!check(lexer::TokenType::Indent)) unexpected();
    advance();

    while (true) {
        if (check(lexer::TokenType::Dedent)) {
            size_t save = pos_;
            advance();
            if (check(lexer::TokenType::Ident) || check(lexer::TokenType::Default)) continue;
            pos_ = save;
            break;
        }
        if (check(lexer::TokenType::Eof)) break;

        auto clause = std::make_unique<ast::SwitchStmtNode::CaseClause>();
        if (match(lexer::TokenType::Default)) {
            clause->is_default = true;   // baseline:
        } else {
            // existent(v): / void(): / fulfilled(v): / breached(e):
            if (!check(lexer::TokenType::Ident)) unexpected();
            std::string ctor = advance().lexeme;
            if (ctor != "existent" && ctor != "void" && ctor != "fulfilled" && ctor != "breached") {
                throw std::runtime_error("recognition: mẫu '" + ctor +
                    "' không hợp lệ (dùng existent, void, fulfilled, breached hoặc baseline)");
            }
            clause->recog_ctor = ctor;
            if (!match(lexer::TokenType::LParen)) unexpected();
            if (ctor == "void") {
                if (!match(lexer::TokenType::RParen)) unexpected();
            } else {
                if (!check(lexer::TokenType::Ident)) unexpected();
                clause->recog_bind = advance().lexeme;
                if (!match(lexer::TokenType::RParen)) unexpected();
            }
        }
        if (!match(lexer::TokenType::Colon)) unexpected();
        if (!check(lexer::TokenType::Indent)) unexpected();
        advance();
        clause->body = parse_case_body();
        sw->cases.push_back(std::move(*clause));
    }

    while (check(lexer::TokenType::Dedent)) {
        match(lexer::TokenType::Dedent);
    }
    if (!match(lexer::TokenType::Semi)) unexpected();
    return sw;
}

std::unique_ptr<ast::ProgramNode> parse_source(const std::string& src) {
    auto tokens = lexer::tokenize(src);
    Parser parser(tokens);
    return parser.parse();
}

}
