#include "lexer.h"
#include "keyword_table.h"
#include <cctype>
#include <cstdlib>
#include <stdexcept>

namespace lexer {

class LexerImpl {
public:
    LexerImpl(const std::string& src) : src_(src), pos_(0), line_(1), col_(0), at_line_start_(true) {
        indent_stack_.push_back(0);
    }

    // Vị trí bắt đầu của token hiện tại (sau khi bỏ khoảng trắng/comment).
    int start_line_ = 1;
    int start_col_ = 1;

    Token next_token() {
        Token t = scan_token();
        if (t.line == 0) {
            t.line = start_line_;
            t.col = start_col_;
        }
        return t;
    }

    Token scan_token() {
        while (true) {
            if (dedents_to_emit_ > 0) {
                dedents_to_emit_--;
                return Token(TokenType::Dedent, "", line_, col_);
            }

            if (pos_ >= src_.size()) return Token(TokenType::Eof, "", line_, col_);

            char c = src_[pos_];

            if (c == '\n') {
                line_++;
                col_ = 0;
                pos_++;
                at_line_start_ = true;
                continue;
            }

            if (at_line_start_) {
                int current_indent = 0;
                while (pos_ < src_.size()) {
                    char c = src_[pos_];
                    if (c == ' ') { current_indent++; pos_++; }
                    else if (c == '\t') { current_indent += 4; pos_++; }
                    else if (c == '\n') {
                        line_++; col_ = 0; pos_++;
                        current_indent = 0;
                    }
                    else break;
                }

                int prev_indent = indent_stack_.empty() ? 0 : indent_stack_.back();

                if (current_indent > prev_indent) {
                    indent_stack_.push_back(current_indent);
                    col_ = current_indent;
                    at_line_start_ = false;
                    return Token(TokenType::Indent, "", line_, col_);
                } else if (current_indent < prev_indent) {
                    int levels = 0;
                    while (!indent_stack_.empty() && current_indent < indent_stack_.back()) {
                        indent_stack_.pop_back();
                        levels++;
                    }
                    if (!indent_stack_.empty() && current_indent != indent_stack_.back()) {
                        throw std::runtime_error("Inconsistent indentation at line " + std::to_string(line_));
                    }
                    dedents_to_emit_ = levels - 1;
                    col_ = 0;
                    at_line_start_ = false;
                    return Token(TokenType::Dedent, "", line_, col_);
                }
                col_ = current_indent;
                at_line_start_ = false;
            }

            if (pos_ >= src_.size()) return Token(TokenType::Eof, "", line_, col_);

            c = src_[pos_];

            if (c == '/' && pos_ + 1 < src_.size() && src_[pos_ + 1] == '/') {
                skip_line_comment();
                continue;
            }
            if (c == '#') {
                return scan_directive();
            }

            if (c == ' ' || c == '\t' || c == '\r') {
                col_++; pos_++;
                continue;
            }

            break;
        }

        start_line_ = line_;
        start_col_ = col_ + 1;
        char c = src_[pos_];

        if (c == 'f' && pos_ + 1 < src_.size() && (src_[pos_ + 1] == '"' || src_[pos_ + 1] == '\'')) {
            pos_++; col_++;
            return scan_fstring(src_[pos_]);
        }

        if (std::isdigit(c)) return scan_number();
        if (std::isalpha(c) || c == '_') return scan_identifier();

        switch (c) {
            case '+':
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '+') {
                    col_ += 2; pos_ += 2; return Token(TokenType::Inc, "++");
                }
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::AddAssign, "+=");
                }
                col_++; pos_++; return Token(TokenType::Add, "+");
            case '*':
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::MulAssign, "*=");
                }
                col_++; pos_++; return Token(TokenType::Mul, "*");
            case '/':
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::DivAssign, "/=");
                }
                col_++; pos_++; return Token(TokenType::Div, "/");
            case '%':
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::ModAssign, "%=");
                }
                col_++; pos_++; return Token(TokenType::Mod, "%");
            case '=': return scan_eq();
            case '!': return scan_ne();
            case '<':
                if (pos_ + 2 < src_.size() && src_[pos_ + 1] == '-' && src_[pos_ + 2] == '>') {
                    col_ += 3; pos_ += 3; return Token(TokenType::DoubleColon, "<->");
                }
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '<') {
                    col_ += 2; pos_ += 2; return Token(TokenType::Shl, "<<");
                }
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::Le, "<=");
                }
                col_++; pos_++; return Token(TokenType::Lt, "<");
            case '>':
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '>') {
                    col_ += 2; pos_ += 2; return Token(TokenType::Shr, ">>");
                }
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::Ge, ">=");
                }
                col_++; pos_++; return Token(TokenType::Gt, ">");
            case '&': col_++; pos_++; return Token(TokenType::BitAnd, "&");
            case '|': col_++; pos_++; return Token(TokenType::BitOr, "|");
            case '^': col_++; pos_++; return Token(TokenType::BitXor, "^");
            case '~': col_++; pos_++; return Token(TokenType::BitNot, "~");
            case '(': col_++; pos_++; return Token(TokenType::LParen, "(");
            case ')': col_++; pos_++; return Token(TokenType::RParen, ")");
            case '{': col_++; pos_++; return Token(TokenType::LBrace, "{");
            case '}': col_++; pos_++; return Token(TokenType::RBrace, "}");
            case '[': col_++; pos_++; return Token(TokenType::LBracket, "[");
            case ']': col_++; pos_++; return Token(TokenType::RBracket, "]");
            case ',': col_++; pos_++; return Token(TokenType::Comma, ",");
            case ';': col_++; pos_++; return Token(TokenType::Semi, ";");
            case ':':
                col_++; pos_++; return Token(TokenType::Colon, ":");
            case '.': col_++; pos_++; return Token(TokenType::Dot, ".");
            case '@': return scan_annotation();
            case '-':
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '-') {
                    col_ += 2; pos_ += 2; return Token(TokenType::Dec, "--");
                }
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
                    col_ += 2; pos_ += 2; return Token(TokenType::SubAssign, "-=");
                }
                if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '>') {
                    col_ += 2; pos_ += 2; return Token(TokenType::RArrow, "->");
                }
                col_++; pos_++; return Token(TokenType::Sub, "-");
            case '"': return scan_string('"');
            case '\'': return scan_string('\'');
            default:
                col_++; pos_++;
                return Token(TokenType::Error, std::string(1, c));
        }
    }

private:
    std::string src_;
    size_t pos_;
    int line_, col_;
    bool at_line_start_;
    int dedents_to_emit_ = 0;
    std::vector<int> indent_stack_;

    Token scan_number() {
        size_t start = pos_;
        bool is_float = false;
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == '.') is_float = true;
            else if (!std::isdigit(c)) break;
            pos_++; col_++;
        }
        TokenType type = is_float ? TokenType::FloatLit : TokenType::IntLit;
        return Token(type, src_.substr(start, pos_ - start), start_line_, start_col_);
    }

    Token scan_identifier() {
        size_t start = pos_;
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (!std::isalnum(c) && c != '_') break;
            pos_++; col_++;
        }
        std::string text = src_.substr(start, pos_ - start);
        auto keywords = get_keywords();
        auto it = keywords.find(text);
        TokenType type = (it != keywords.end()) ? it->second : TokenType::Ident;
        return Token(type, text, start_line_, start_col_);
    }

    Token scan_eq() {
        if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
            col_ += 2; pos_ += 2;
            return Token(TokenType::Eq, "==");
        }
        col_++; pos_++;
        return Token(TokenType::Assign, "=");
    }

    Token scan_ne() {
        if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
            col_ += 2; pos_ += 2;
            return Token(TokenType::Ne, "!=");
        }
        col_++; pos_++;
        return Token(TokenType::Error, "!");
    }

    Token scan_lt() {
        if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
            col_ += 2; pos_ += 2;
            return Token(TokenType::Le, "<=");
        }
        col_++; pos_++;
        return Token(TokenType::Lt, "<");
    }

    Token scan_gt() {
        if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '=') {
            col_ += 2; pos_ += 2;
            return Token(TokenType::Ge, ">=");
        }
        col_++; pos_++;
        return Token(TokenType::Gt, ">");
    }

    Token scan_arrow() {
        if (pos_ + 1 < src_.size() && src_[pos_ + 1] == '>') {
            col_ += 2; pos_ += 2;
            return Token(TokenType::RArrow, "->");
        }
        col_++; pos_++;
        return Token(TokenType::Sub, "-");
    }

    Token scan_string(char quote) {
        pos_++; col_++;
        size_t start = pos_;
        while (pos_ < src_.size() && src_[pos_] != quote) {
            if (src_[pos_] == '\\') pos_++;
            pos_++; col_++;
        }
        std::string val = src_.substr(start, pos_ - start);
        if (pos_ < src_.size()) { pos_++; col_++; }
        TokenType type = (quote == '\'') ? TokenType::CharLit : TokenType::StringLit;
        return Token(type, val, start_line_, start_col_);
    }

    Token scan_fstring(char quote) {
        pos_++; col_++;
        size_t start = pos_;
        while (pos_ < src_.size() && src_[pos_] != quote) {
            if (src_[pos_] == '{') {
                pos_++; col_++;
                while (pos_ < src_.size() && src_[pos_] != '}') {
                    if (src_[pos_] == '\\') pos_++;
                    pos_++; col_++;
                }
                if (pos_ < src_.size()) { pos_++; col_++; }
            } else if (src_[pos_] == '\\') {
                pos_ += 2; col_ += 2;
            } else {
                pos_++; col_++;
            }
        }
        std::string val = src_.substr(start, pos_ - start);
        if (pos_ < src_.size()) { pos_++; col_++; }
        return Token(TokenType::FStringLit, val, start_line_, start_col_);
    }

    void skip_line_comment() {
        while (pos_ < src_.size() && src_[pos_] != '\n') {
            pos_++; col_++;
        }
        if (pos_ < src_.size()) {
            pos_++;
            line_++;
            col_ = 0;
        }
        at_line_start_ = true;
    }

    Token scan_directive() {
        // Vị trí của chính chỉ thị (không phải của token trước đó): dùng cho thông báo lỗi.
        start_line_ = line_;
        start_col_ = col_ + 1;
        size_t start = pos_;
        pos_++; col_++;
        while (pos_ < src_.size() && (std::isalnum(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '_')) {
            pos_++; col_++;
        }
        std::string directive = src_.substr(start, pos_ - start);
        if (directive == "#Pre_Descent") {
            return Token(TokenType::Pre_Descent, directive, start_line_, start_col_);
        }
        if (directive == "#Beginning_Eden") {
            skip_line_comment();
            return Token(TokenType::Beginning_Eden, directive, start_line_, start_col_);
        }
        skip_line_comment();
        return Token(TokenType::Error, directive);
    }

    Token scan_annotation() {
        size_t start = pos_;
        pos_++; col_++;
        while (pos_ < src_.size() && (std::isalnum(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '_')) {
            pos_++; col_++;
        }
        std::string annotation = src_.substr(start, pos_ - start);
        return Token(TokenType::Annotation, annotation, start_line_, start_col_);
    }
};

std::vector<Token> tokenize(const std::string& src) {
    std::vector<Token> tokens;
    LexerImpl lexer(src);
    while (true) {
        Token tok = lexer.next_token();
        tokens.push_back(tok);
        if (tok.type == TokenType::Eof || tok.type == TokenType::Error) break;
    }
    return tokens;
}

}