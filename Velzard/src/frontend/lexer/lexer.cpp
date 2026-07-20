#include "lexer.h"
#include <cctype>
#include <unordered_map>
#include <stdexcept>

namespace lexer {

static std::unordered_map<std::string, TokenType> keywords = {
    {"let", TokenType::Let},
    {"const", TokenType::Const},
    {"var", TokenType::Var},
    {"func", TokenType::Func},
    {"class", TokenType::Class},
    {"struct", TokenType::Struct},
    {"if", TokenType::If},
    {"else", TokenType::Else},
    {"elif", TokenType::Elif},
    {"while", TokenType::While},
    {"for", TokenType::For},
    {"in", TokenType::In},
    {"break", TokenType::Break},
    {"continue", TokenType::Continue},
    {"return", TokenType::Return},
    {"i32", TokenType::I32}, {"i64", TokenType::I64},
    {"u32", TokenType::U32}, {"u64", TokenType::U64},
    {"f32", TokenType::F32}, {"f64", TokenType::F64},
    {"bool", TokenType::Bool}, {"string", TokenType::StringKw},
    {"char", TokenType::CharKw}, {"void", TokenType::Void},
    {"and", TokenType::And}, {"or", TokenType::Or}, {"not", TokenType::Not},
    {"freeze", TokenType::Freeze},
    {"thaw", TokenType::Thaw},
    {"crystal", TokenType::Crystal},
    {"preserve", TokenType::Preserve},
    {"suspend", TokenType::Suspend},
    {"fixation", TokenType::Fixation},
    {"still", TokenType::Still},
    {"frost", TokenType::Frost},
    {"eternal", TokenType::Eternal},
    {"absolute", TokenType::Absolute},
};

static bool is_ident_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

static bool is_ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

static std::string read_string(const std::string& src, size_t& i, int line, int col) {
    if (src[i] != '"') {
        throw std::runtime_error("Expected '\"' at " + std::to_string(line) + ":" + std::to_string(col));
    }
    i++;
    std::string result;
    while (i < src.size() && src[i] != '"') {
        if (src[i] == '\\' && i + 1 < src.size()) {
            i++;
            char next = src[i++];
            if (next == 'n') result += '\n';
            else if (next == 't') result += '\t';
            else if (next == '"') result += '"';
            else if (next == '\\') result += '\\';
            else { result += '\\'; result += next; }
        } else {
            result += src[i++];
        }
    }
    if (i >= src.size()) {
        throw std::runtime_error("Unterminated string at " + std::to_string(line) + ":" + std::to_string(col));
    }
    i++;
    return result;
}

static char read_char(const std::string& src, size_t& i, int line, int col) {
    if (src[i] != '\'') {
        throw std::runtime_error("Expected '\\'' at " + std::to_string(line) + ":" + std::to_string(col));
    }
    i++;
    char result = 0;
    if (i < src.size() && src[i] == '\\' && i + 1 < src.size()) {
        i++;
        char next = src[i++];
        if (next == 'n') result = '\n';
        else if (next == 't') result = '\t';
        else if (next == '\\') result = '\\';
        else if (next == '\'') result = '\'';
        else result = next;
    } else if (i < src.size()) {
        result = src[i++];
    } else {
        throw std::runtime_error("Unterminated char at " + std::to_string(line) + ":" + std::to_string(col));
    }
    if (i >= src.size() || src[i] != '\'') {
        throw std::runtime_error("Unterminated char at " + std::to_string(line) + ":" + std::to_string(col));
    }
    i++;
    return result;
}

std::vector<Token> tokenize(const std::string& src) {
    std::vector<Token> tokens;
    size_t i = 0;
    int line = 1;
    int col = 1;

    auto skip_comment = [&]() {
        while (i < src.size() && src[i] != '\n') { i++; col++; }
    };

    while (i < src.size()) {
        char c = src[i];

        if (c == '\n') {
            line++; col = 1; i++;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) { col++; i++; continue; }

        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            skip_comment();
            continue;
        }

        if (c == '"') {
            int start_col = col;
            std::string str = read_string(src, i, line, col);
            tokens.emplace_back(TokenType::String, str, line, start_col);
            continue;
        }

        if (c == '\'') {
            int start_col = col;
            char ch = read_char(src, i, line, col);
            tokens.emplace_back(TokenType::Char, std::string(1, ch), line, start_col);
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(c))) {
            int start_col = col;
            size_t start = i;
            bool is_float = false;
            while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) { i++; col++; }
            if (i < src.size() && src[i] == '.') {
                is_float = true;
                i++; col++;
                while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) { i++; col++; }
            }
            std::string num = src.substr(start, i - start);
            tokens.emplace_back(is_float ? TokenType::Float : TokenType::Number, num, line, start_col);
            continue;
        }

        if (c == '(') { tokens.emplace_back(TokenType::LeftParen, "(", line, col); col++; i++; continue; }
        if (c == ')') { tokens.emplace_back(TokenType::RightParen, ")", line, col); col++; i++; continue; }
        if (c == '{') { tokens.emplace_back(TokenType::LeftBrace, "{", line, col); col++; i++; continue; }
        if (c == '}') { tokens.emplace_back(TokenType::RightBrace, "}", line, col); col++; i++; continue; }
        if (c == '[') { tokens.emplace_back(TokenType::LeftBracket, "[", line, col); col++; i++; continue; }
        if (c == ']') { tokens.emplace_back(TokenType::RightBracket, "]", line, col); col++; i++; continue; }
        if (c == ',') { tokens.emplace_back(TokenType::Comma, ",", line, col); col++; i++; continue; }
        if (c == ';') { tokens.emplace_back(TokenType::Semicolon, ";", line, col); col++; i++; continue; }
        if (c == '.') { tokens.emplace_back(TokenType::Dot, ".", line, col); col++; i++; continue; }

        if (c == '+') { tokens.emplace_back(TokenType::Add, "+", line, col); col++; i++; continue; }
        if (c == '-') { tokens.emplace_back(TokenType::Sub, "-", line, col); col++; i++; continue; }
        if (c == '*') { tokens.emplace_back(TokenType::Mul, "*", line, col); col++; i++; continue; }
        if (c == '/') { tokens.emplace_back(TokenType::Div, "/", line, col); col++; i++; continue; }
        if (c == '%') { tokens.emplace_back(TokenType::Mod, "%", line, col); col++; i++; continue; }
        if (c == '<') {
            if (i + 1 < src.size() && src[i + 1] == '=') {
                tokens.emplace_back(TokenType::Le, "<=", line, col); i += 2; col += 2;
            } else {
                tokens.emplace_back(TokenType::Lt, "<", line, col); col++; i++;
            }
            continue;
        }
        if (c == '>') {
            if (i + 1 < src.size() && src[i + 1] == '=') {
                tokens.emplace_back(TokenType::Ge, ">=", line, col); i += 2; col += 2;
            } else {
                tokens.emplace_back(TokenType::Gt, ">", line, col); col++; i++;
            }
            continue;
        }
        if (c == '=') {
            if (i + 1 < src.size() && src[i + 1] == '=') {
                tokens.emplace_back(TokenType::Eq, "==", line, col); i += 2; col += 2;
            } else {
                tokens.emplace_back(TokenType::Assign, "=", line, col); col++; i++;
            }
            continue;
        }
        if (c == '!') {
            if (i + 1 < src.size() && src[i + 1] == '=') {
                tokens.emplace_back(TokenType::Ne, "!=", line, col); i += 2; col += 2;
            } else {
                tokens.emplace_back(TokenType::Error, "!", line, col); col++; i++;
            }
            continue;
        }

        if (is_ident_start(c)) {
            int start_col = col;
            size_t start = i;
            while (i < src.size() && is_ident_char(src[i])) { i++; col++; }
            std::string word = src.substr(start, i - start);
            auto it = keywords.find(word);
            if (it != keywords.end()) {
                tokens.emplace_back(it->second, word, line, start_col);
            } else {
                tokens.emplace_back(TokenType::Ident, word, line, start_col);
            }
            continue;
        }

        tokens.emplace_back(TokenType::Error, std::string(1, c), line, col);
        i++; col++;
    }

    tokens.emplace_back(TokenType::Eof, "", line, col);
    return tokens;
}

}
