#include "parser.h"
#include "../lexer/lexer.h"
#include "../ast/ast.h"

#include <stdexcept>
#include <vector>
#include <memory>

namespace parser {

using lexer::Token;
using lexer::TokenType;
using ast::BinaryOp;
using ast::UnaryOp;

class Parser {
public:
    explicit Parser(const std::vector<Token>& toks) : tokens_(toks), pos_(0) {}

    std::unique_ptr<ast::ProgramNode> parse_program() {
        auto prog = std::make_unique<ast::ProgramNode>();
        while (!at_end()) {
            if (peek().type == TokenType::Semicolon) { advance(); continue; }
            prog->statements.push_back(parse_statement());
        }
        return prog;
    }

private:
    const std::vector<Token>& tokens_;
    size_t pos_;

    const Token& peek() const { return tokens_[pos_]; }
    const Token& peek_at(size_t off) const {
        if (pos_ + off >= tokens_.size()) return tokens_.back();
        return tokens_[pos_ + off];
    }
    bool at_end() const { return peek().type == TokenType::Eof; }
    const Token& advance() { return tokens_[pos_++]; }
    bool check(TokenType t) const { return !at_end() && peek().type == t; }
    bool match(TokenType t) {
        if (check(t)) { advance(); return true; }
        return false;
    }
    void expect(TokenType t, const std::string& what) {
        if (!check(t)) {
            throw std::runtime_error("[Velzard Parse ERROR] Expected " + what +
                " at " + std::to_string(peek().line) + ":" + std::to_string(peek().col) +
                " but got '" + peek().lexeme + "'");
        }
        advance();
    }

    std::unique_ptr<ast::Node> parse_statement() {
        TokenType t = peek().type;
        switch (t) {
            case TokenType::Let:
            case TokenType::Const:
            case TokenType::Var:    return parse_var_decl();
            case TokenType::Freeze: return parse_freeze();
            case TokenType::Thaw:   return parse_thaw();
            case TokenType::Crystal: return parse_crystal();
            case TokenType::Preserve: return parse_preserve();
            case TokenType::Suspend: return parse_suspend();
            case TokenType::Fixation: return parse_fixation();
            case TokenType::Still:  return parse_still();
            case TokenType::Frost:  return parse_frost();
            case TokenType::Eternal: return parse_eternal();
            case TokenType::Absolute: return parse_absolute();
            case TokenType::If:     return parse_if();
            case TokenType::While:  return parse_while();
            case TokenType::For:    return parse_for();
            case TokenType::Return: return parse_return();
            case TokenType::Break:  { advance(); expect(TokenType::Semicolon, "';'"); return std::make_unique<ast::BreakStmtNode>(); }
            case TokenType::Continue: { advance(); expect(TokenType::Semicolon, "';'"); return std::make_unique<ast::ContinueStmtNode>(); }
            case TokenType::Func:
            case TokenType::Class:
            case TokenType::Struct: return parse_func_def();
            case TokenType::LeftBrace: return parse_block_as_node();
            default: {
                auto expr = parse_expression();
                if (check(TokenType::Assign)) {
                    advance();
                    auto value = parse_expression();
                    auto node = std::make_unique<ast::AssignNode>();
                    node->target = std::move(expr);
                    node->value = std::move(value);
                    expect(TokenType::Semicolon, "';'");
                    return node;
                }
                auto node = std::make_unique<ast::ExprStmtNode>();
                node->expression = std::move(expr);
                expect(TokenType::Semicolon, "';'");
                return node;
            }
        }
    }

    std::unique_ptr<ast::BlockNode> parse_block() {
        expect(TokenType::LeftBrace, "'{'");
        auto block = std::make_unique<ast::BlockNode>();
        while (!check(TokenType::RightBrace) && !at_end()) {
            if (check(TokenType::Semicolon)) { advance(); continue; }
            block->statements.push_back(parse_statement());
        }
        expect(TokenType::RightBrace, "'}'");
        return block;
    }

    std::unique_ptr<ast::Node> parse_block_as_node() {
        return parse_block();
    }

    std::unique_ptr<ast::VarDeclNode> parse_var_decl() {
        TokenType kw = advance().type;
        std::string name = expect_ident();
        std::string type;
        if (is_type_keyword(peek().type)) {
            type = advance().lexeme;
        }
        expect(TokenType::Assign, "'='");
        auto init = parse_expression();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::VarDeclNode>();
        node->name = name;
        node->type = type;
        node->initializer = std::move(init);
        node->is_mutable = (kw != TokenType::Const);
        return node;
    }

    std::unique_ptr<ast::FreezeDeclNode> parse_freeze() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Assign, "'='");
        auto init = parse_expression();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::FreezeDeclNode>();
        node->name = name;
        node->initializer = std::move(init);
        return node;
    }

    std::unique_ptr<ast::ThawStmtNode> parse_thaw() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::ThawStmtNode>();
        node->name = name;
        return node;
    }

    std::unique_ptr<ast::CrystalDeclNode> parse_crystal() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::LeftBrace, "'{'");
        auto node = std::make_unique<ast::CrystalDeclNode>();
        node->name = name;
        while (!check(TokenType::RightBrace) && !at_end()) {
            if (check(TokenType::Semicolon)) { advance(); continue; }
            std::string field = expect_ident();
            expect(TokenType::Assign, "'='");
            auto val = parse_expression();
            expect(TokenType::Semicolon, "';'");
            node->field_names.push_back(field);
            node->field_values.push_back(std::move(val));
        }
        expect(TokenType::RightBrace, "'}'");
        return node;
    }

    std::unique_ptr<ast::PreserveStmtNode> parse_preserve() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::PreserveStmtNode>();
        node->name = name;
        return node;
    }

    std::unique_ptr<ast::SuspendStmtNode> parse_suspend() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::SuspendStmtNode>();
        node->name = name;
        return node;
    }

    std::unique_ptr<ast::FixationStmtNode> parse_fixation() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::FixationStmtNode>();
        node->name = name;
        return node;
    }

    std::unique_ptr<ast::StillBlockNode> parse_still() {
        advance();
        auto node = std::make_unique<ast::StillBlockNode>();
        node->body = parse_block();
        return node;
    }

    std::unique_ptr<ast::FrostStmtNode> parse_frost() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Assign, "'='");
        auto init = parse_expression();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::FrostStmtNode>();
        node->name = name;
        node->initializer = std::move(init);
        return node;
    }

    std::unique_ptr<ast::EternalBlockNode> parse_eternal() {
        advance();
        auto node = std::make_unique<ast::EternalBlockNode>();
        node->body = parse_block();
        return node;
    }

    std::unique_ptr<ast::AbsoluteDeclNode> parse_absolute() {
        advance();
        std::string name = expect_ident();
        expect(TokenType::Assign, "'='");
        auto init = parse_expression();
        expect(TokenType::Semicolon, "';'");
        auto node = std::make_unique<ast::AbsoluteDeclNode>();
        node->name = name;
        node->initializer = std::move(init);
        return node;
    }

    std::unique_ptr<ast::IfStmtNode> parse_if() {
        advance();
        expect(TokenType::LeftParen, "'('");
        auto cond = parse_expression();
        expect(TokenType::RightParen, "')'");
        auto node = std::make_unique<ast::IfStmtNode>();
        node->condition = std::move(cond);
        node->then_block = parse_block();
        while (check(TokenType::Elif)) {
            advance();
            expect(TokenType::LeftParen, "'('");
            auto c = parse_expression();
            expect(TokenType::RightParen, "')'");
            auto b = parse_block();
            node->elifs.emplace_back(std::move(c), std::move(b));
        }
        if (check(TokenType::Else)) {
            advance();
            node->else_block = parse_block();
        }
        return node;
    }

    std::unique_ptr<ast::WhileStmtNode> parse_while() {
        advance();
        expect(TokenType::LeftParen, "'('");
        auto cond = parse_expression();
        expect(TokenType::RightParen, "')'");
        auto body = parse_block();
        auto node = std::make_unique<ast::WhileStmtNode>();
        node->condition = std::move(cond);
        node->body = std::move(body);
        return node;
    }

    std::unique_ptr<ast::ForStmtNode> parse_for() {
        advance();
        std::string var = expect_ident();
        expect(TokenType::In, "'in'");
        auto iter = parse_expression();
        auto body = parse_block();
        auto node = std::make_unique<ast::ForStmtNode>();
        node->var = var;
        node->iterable = std::move(iter);
        node->body = std::move(body);
        return node;
    }

    std::unique_ptr<ast::ReturnStmtNode> parse_return() {
        advance();
        auto node = std::make_unique<ast::ReturnStmtNode>();
        if (!check(TokenType::Semicolon)) {
            node->value = parse_expression();
        }
        expect(TokenType::Semicolon, "';'");
        return node;
    }

    std::unique_ptr<ast::FuncDefNode> parse_func_def() {
        TokenType kw = advance().type;
        std::string name = expect_ident();
        std::vector<std::string> params;
        if (kw == TokenType::Func) {
            expect(TokenType::LeftParen, "'('");
            if (!check(TokenType::RightParen)) {
                params.push_back(expect_ident());
                while (match(TokenType::Comma)) {
                    params.push_back(expect_ident());
                }
            }
            expect(TokenType::RightParen, "')'");
        }
        auto body = parse_block();
        auto node = std::make_unique<ast::FuncDefNode>();
        node->name = name;
        if (kw == TokenType::Class) node->kind = "class";
        else if (kw == TokenType::Struct) node->kind = "struct";
        else node->kind = "func";
        node->params = std::move(params);
        node->body = std::move(body);
        return node;
    }

    std::unique_ptr<ast::Node> parse_expression() {
        return parse_or();
    }

    std::unique_ptr<ast::Node> parse_binary(int min_prec, TokenType t1, BinaryOp o1, TokenType t2, BinaryOp o2,
                                            std::unique_ptr<ast::Node>(Parser::*next)()) {
        auto left = (this->*next)();
        while (check(t1) || check(t2)) {
            BinaryOp op;
            if (match(t1)) op = o1; else { match(t2); op = o2; }
            auto right = (this->*next)();
            auto node = std::make_unique<ast::BinaryExprNode>();
            node->op = op;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        }
        return left;
    }

    std::unique_ptr<ast::Node> parse_or() {
        return parse_binary(0, TokenType::Or, BinaryOp::Or, TokenType::Or, BinaryOp::Or, &Parser::parse_and);
    }
    std::unique_ptr<ast::Node> parse_and() {
        auto left = parse_equality();
        while (check(TokenType::And)) {
            advance();
            auto right = parse_equality();
            auto node = std::make_unique<ast::BinaryExprNode>();
            node->op = BinaryOp::And;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        }
        return left;
    }
    std::unique_ptr<ast::Node> parse_equality() {
        auto left = parse_relational();
        while (check(TokenType::Eq) || check(TokenType::Ne)) {
            BinaryOp op = match(TokenType::Eq) ? BinaryOp::Eq : BinaryOp::Ne;
            auto right = parse_relational();
            auto node = std::make_unique<ast::BinaryExprNode>();
            node->op = op;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        }
        return left;
    }
    std::unique_ptr<ast::Node> parse_relational() {
        auto left = parse_additive();
        while (check(TokenType::Lt) || check(TokenType::Gt) || check(TokenType::Le) || check(TokenType::Ge)) {
            BinaryOp op;
            if (match(TokenType::Lt)) op = BinaryOp::Lt;
            else if (match(TokenType::Gt)) op = BinaryOp::Gt;
            else if (match(TokenType::Le)) op = BinaryOp::Le;
            else { match(TokenType::Ge); op = BinaryOp::Ge; }
            auto right = parse_additive();
            auto node = std::make_unique<ast::BinaryExprNode>();
            node->op = op;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        }
        return left;
    }
    std::unique_ptr<ast::Node> parse_additive() {
        auto left = parse_term();
        while (check(TokenType::Add) || check(TokenType::Sub)) {
            BinaryOp op = BinaryOp::Add;
            if (match(TokenType::Add)) op = BinaryOp::Add;
            else { advance(); op = BinaryOp::Sub; }
            auto right = parse_term();
            auto node = std::make_unique<ast::BinaryExprNode>();
            node->op = op;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        }
        return left;
    }
    std::unique_ptr<ast::Node> parse_term() {
        auto left = parse_unary();
        while (check(TokenType::Mul) || check(TokenType::Div) || check(TokenType::Mod)) {
            BinaryOp op;
            if (match(TokenType::Mul)) op = BinaryOp::Mul;
            else if (match(TokenType::Div)) op = BinaryOp::Div;
            else { match(TokenType::Mod); op = BinaryOp::Mod; }
            auto right = parse_unary();
            auto node = std::make_unique<ast::BinaryExprNode>();
            node->op = op;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        }
        return left;
    }

    std::unique_ptr<ast::Node> parse_unary() {
        if (check(TokenType::Sub)) {
            advance();
            auto operand = parse_unary();
            auto node = std::make_unique<ast::UnaryExprNode>();
            node->op = UnaryOp::Neg;
            node->operand = std::move(operand);
            return node;
        }
        if (check(TokenType::Not)) {
            advance();
            auto operand = parse_unary();
            auto node = std::make_unique<ast::UnaryExprNode>();
            node->op = UnaryOp::Not;
            node->operand = std::move(operand);
            return node;
        }
        return parse_postfix();
    }

    std::unique_ptr<ast::Node> parse_postfix() {
        auto node = parse_primary();
        while (true) {
            if (check(TokenType::LeftParen)) {
                advance();
                auto call = std::make_unique<ast::FuncCallNode>();
                if (node->kind == ast::NodeKind::Identifier) {
                    call->callee = static_cast<ast::IdentifierNode*>(node.get())->name;
                } else {
                    throw std::runtime_error("[Velzard Parse ERROR] Invalid call target at " +
                        std::to_string(node->line) + ":" + std::to_string(node->col));
                }
                if (!check(TokenType::RightParen)) {
                    call->args.push_back(parse_expression());
                    while (match(TokenType::Comma)) {
                        call->args.push_back(parse_expression());
                    }
                }
                expect(TokenType::RightParen, "')'");
                node = std::move(call);
            } else if (check(TokenType::Dot)) {
                advance();
                std::string field = expect_ident();
                auto mem = std::make_unique<ast::MemberExprNode>();
                mem->object = std::move(node);
                mem->field = field;
                node = std::move(mem);
            } else if (check(TokenType::LeftBracket)) {
                advance();
                auto idx = std::make_unique<ast::IndexExprNode>();
                idx->array = std::move(node);
                idx->index = parse_expression();
                expect(TokenType::RightBracket, "']'");
                node = std::move(idx);
            } else if (check(TokenType::Assign) || check(TokenType::Semicolon) ||
                       check(TokenType::RightParen) || check(TokenType::Comma) ||
                       check(TokenType::RightBrace) || is_keyword_stop(peek().type)) {
                break;
            } else {
                break;
            }
        }
        return node;
    }

    std::unique_ptr<ast::Node> parse_primary() {
        Token t = peek();
        switch (t.type) {
            case TokenType::Number: {
                advance();
                auto node = std::make_unique<ast::LiteralNode>();
                node->lit_kind = ast::LiteralKind::Int;
                node->value = t.lexeme;
                return node;
            }
            case TokenType::Float: {
                advance();
                auto node = std::make_unique<ast::LiteralNode>();
                node->lit_kind = ast::LiteralKind::Float;
                node->value = t.lexeme;
                return node;
            }
            case TokenType::String: {
                advance();
                auto node = std::make_unique<ast::LiteralNode>();
                node->lit_kind = ast::LiteralKind::String;
                node->value = t.lexeme;
                return node;
            }
            case TokenType::Char: {
                advance();
                auto node = std::make_unique<ast::LiteralNode>();
                node->lit_kind = ast::LiteralKind::Char;
                node->value = t.lexeme;
                return node;
            }
            case TokenType::Ident: {
                advance();
                auto node = std::make_unique<ast::IdentifierNode>();
                node->name = t.lexeme;
                return node;
            }
            case TokenType::LeftBrace: {
                return parse_block_as_node();
            }
            case TokenType::LeftBracket: {
                return parse_array_literal();
            }
            case TokenType::LeftParen: {
                advance();
                auto expr = parse_expression();
                expect(TokenType::RightParen, "')'");
                return expr;
            }
            case TokenType::Func:
            case TokenType::Class:
            case TokenType::Struct: {
                return parse_func_def();
            }
            default:
                throw std::runtime_error("[Velzard Parse ERROR] Unexpected token '" + t.lexeme +
                    "' at " + std::to_string(t.line) + ":" + std::to_string(t.col));
        }
    }

    std::unique_ptr<ast::ArrayLitNode> parse_array_literal() {
        expect(TokenType::LeftBracket, "'['");
        auto node = std::make_unique<ast::ArrayLitNode>();
        while (!check(TokenType::RightBracket) && !at_end()) {
            if (check(TokenType::Semicolon)) { advance(); continue; }
            node->elements.push_back(parse_expression());
            if (!check(TokenType::RightBracket)) {
                expect(TokenType::Comma, "','");
            }
        }
        expect(TokenType::RightBracket, "']'");
        return node;
    }

    std::string expect_ident() {
        if (!check(TokenType::Ident)) {
            throw std::runtime_error("[Velzard Parse ERROR] Expected identifier at " +
                std::to_string(peek().line) + ":" + std::to_string(peek().col) +
                " but got '" + peek().lexeme + "'");
        }
        return advance().lexeme;
    }

    static bool is_type_keyword(TokenType t) {
        switch (t) {
            case TokenType::I32: case TokenType::I64: case TokenType::U32: case TokenType::U64:
            case TokenType::F32: case TokenType::F64: case TokenType::Bool:
            case TokenType::StringKw: case TokenType::CharKw: case TokenType::Void:
                return true;
            default:
                return false;
        }
    }

    static bool is_keyword_stop(TokenType t) {
        switch (t) {
            case TokenType::Let: case TokenType::Const: case TokenType::Var:
            case TokenType::If: case TokenType::While: case TokenType::For:
            case TokenType::Return: case TokenType::Func: case TokenType::Class:
            case TokenType::Struct: case TokenType::Freeze: case TokenType::Thaw:
            case TokenType::Crystal: case TokenType::Preserve: case TokenType::Suspend:
            case TokenType::Fixation: case TokenType::Still: case TokenType::Frost:
            case TokenType::Eternal: case TokenType::Absolute: case TokenType::Break:
            case TokenType::Continue: case TokenType::Eof:
                return true;
            default:
                return false;
        }
    }
};

std::unique_ptr<ast::ProgramNode> parse_source(const std::string& src) {
    std::vector<Token> tokens = lexer::tokenize(src);
    Parser parser(tokens);
    auto prog = parser.parse_program();
    for (const auto& tok : tokens) {
        if (tok.type == lexer::TokenType::Error && !tok.lexeme.empty() && tok.lexeme != "\n") {
            throw std::runtime_error("[Velzard Lex ERROR] Unexpected character '" + tok.lexeme +
                "' at " + std::to_string(tok.line) + ":" + std::to_string(tok.col));
        }
    }
    return prog;
}

}
