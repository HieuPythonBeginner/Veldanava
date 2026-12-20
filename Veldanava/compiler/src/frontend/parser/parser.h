#pragma once
#include "../ast/ast.h"
#include "../lexer/token.h"
#include <vector>
#include <memory>
#include <string>
#include <unordered_set>

namespace parser {

class Parser {
public:
    Parser(const std::vector<lexer::Token>& tokens);
    std::unique_ptr<ast::ProgramNode> parse();

private:
    const std::vector<lexer::Token>& tokens_;
    size_t pos_;
    bool has_beginning_eden_ = false;
    bool has_god_mode_ = false;
    bool has_basic_features_ = false;
    bool is_sovereign_ = false;
    // Đang đọc trực tiếp thân genus/composaggregate (field và method cần phạm vi).
    bool in_class_body_ = false;
    // Phạm vi đã đọc cho field, chờ genesis_statement áp vào VarDecl.
    ast::Visibility pending_vis_ = ast::Visibility::None;
    int bridge_line_ = -1;  // dòng của '->+<-' gần nhất (toán tử cùng dòng được cấp phép ngầm)
    bool pending_inline_sanction_ = false;  // đặt bởi 'Sanction ->+<- genesis', đọc trong genesis_declaration
    std::unordered_set<std::string> genesis_keywords_;

    lexer::Token peek() const;
    lexer::Token prev() const;
    lexer::Token advance();
    [[noreturn]] void unexpected() const;
    bool match(lexer::TokenType type);
    bool check(lexer::TokenType type) const;

    std::unique_ptr<ast::Node> genesis_declaration();
    std::unique_ptr<ast::Node> genesis_statement();
    std::unique_ptr<ast::Node> genesis_block_body(bool require_semi = false);
    ast::Visibility parse_visibility_opt();
    std::vector<std::string> used_visibilities_;
    std::vector<std::string> granted_visibilities_;
    std::vector<std::string> used_types_;
    std::vector<std::string> granted_types_;
    bool granted_all_types_ = false;
    std::vector<std::string> used_var_kinds_;     // loại biến đã dùng (ngoài dòng cầu nối)
    std::vector<std::string> granted_var_kinds_;  // loại biến đã được Sanction cấp
    void note_var_kind(lexer::TokenType kw);
    bool granted_ops_ = false;
    lexer::Token peek_at(std::size_t k) const;
    // Loại token đứng đầu khai báo, bỏ qua phạm vi (nếu có) để kiểm tra tiền tố genesis.
    lexer::TokenType head_type_after_visibility() const;
    [[noreturn]] void missing_visibility(const std::string& what, const std::string& name) const;

    std::string parse_type_name();

    std::unique_ptr<ast::Node> expression();
    std::unique_ptr<ast::Node> assignment();
    std::unique_ptr<ast::Node> or_expr();
    std::unique_ptr<ast::Node> and_expr();
    std::unique_ptr<ast::Node> bitwise_or_expr();
    std::unique_ptr<ast::Node> bitwise_xor_expr();
    std::unique_ptr<ast::Node> bitwise_and_expr();
    std::unique_ptr<ast::Node> shift_expr();
    std::unique_ptr<ast::Node> comparison();
    std::unique_ptr<ast::Node> term();
    std::unique_ptr<ast::Node> factor();
    std::unique_ptr<ast::Node> unary();
    std::unique_ptr<ast::Node> primary();
    std::unique_ptr<ast::Node> postfix(std::unique_ptr<ast::Node> expr);
    std::vector<std::unique_ptr<ast::Node>> parse_call_args();

    void check_permission(const std::string& feature);
    bool god_mode_enabled() const;
    bool basic_features_enabled() const;
    void require_god_mode(const std::string& feature);
    void require_basic_features(const std::string& feature);
    bool keyword_uses_allowed() const;
    void consume_genesis_if_present();

    // Thiết kế Genesis "luật hai nấc":
    //   Nấc 1 — statement cấu trúc mặc định PHẢI có prefix `genesis`.
    //   Nấc 2 — block `Genesis:` khai báo keyword một lần → viết trần được.
    //           (Sovereign @star_king / genesis; cũng mở khóa viết tràn.)
    // Trả về true nếu statement bắt đầu bằng token `type` cần prefix mà
    // chưa được cấp; đồng thời xuất tên keyword cần báo lỗi.
    bool structural_keyword_needs_prefix(lexer::TokenType type, std::string& kw_out);
    bool structural_keyword_name(lexer::TokenType type, std::string& kw_out);
    void begin_keyword_license();
    std::string fused_conflict_message() const;
    bool keyword_prefix_missing(std::string& need_kw);
    std::string kw_license_;  // từ khóa vừa được cấp phép bởi 'sanction ->+<- genesis' (dùng một lần)

    std::unique_ptr<ast::Node> parse_incorporate();
    std::unique_ptr<ast::Node> parse_namespace();
    std::unique_ptr<ast::Node> parse_export();
    std::unique_ptr<ast::Node> parse_sanction();
    std::unique_ptr<ast::Node> parse_genesis_keyword_block();
    std::unique_ptr<ast::Node> parse_switch();
    std::unique_ptr<ast::Node> parse_recognition();
    std::unique_ptr<ast::Node> parse_case_body();
    std::unique_ptr<ast::Node> parse_fstring();
};

std::unique_ptr<ast::ProgramNode> parse_source(const std::string& src);
void check_licenses(ast::ProgramNode* program);
void validate_sanctions(ast::ProgramNode* program);

}
