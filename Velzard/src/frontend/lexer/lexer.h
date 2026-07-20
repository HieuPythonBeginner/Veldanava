#pragma once
#include <string>
#include <vector>

namespace lexer {

enum class TokenType {
    Ident,
    Number,
    Float,
    String,
    Char,
    Let,
    Const,
    Var,
    Func,
    Class,
    Struct,
    If,
    Else,
    Elif,
    While,
    For,
    In,
    Break,
    Continue,
    Return,
    I32, I64, U32, U64, F32, F64, Bool, StringKw, CharKw, Void,
    And, Or, Not,
    Freeze, Thaw, Crystal, Preserve, Suspend, Fixation, Still, Frost, Eternal, Absolute,
    Add, Sub, Mul, Div, Mod,
    Lt, Gt, Le, Ge, Eq, Ne,
    Assign,
    LeftParen, RightParen,
    LeftBrace, RightBrace,
    LeftBracket, RightBracket,
    Comma, Semicolon, Dot,
    Eof,
    Error
};

struct Token {
    TokenType type;
    std::string lexeme;
    int line;
    int col;
    Token(TokenType t, const std::string& l, int ln = 0, int c = 0)
        : type(t), lexeme(l), line(ln), col(c) {}
};

std::vector<Token> tokenize(const std::string& src);

}
