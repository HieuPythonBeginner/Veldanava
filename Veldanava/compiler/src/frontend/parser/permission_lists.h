#pragma once
#include <string>
#include <unordered_set>

namespace parser {

inline const std::unordered_set<std::string>& get_language_keywords() {
    static const std::unordered_set<std::string> kws = {
        "if", "else", "elif", "while", "for", "in",
        "return", "break", "continue",
        "let", "const", "var",
        "func", "class", "struct", "ptr", "ref",
        "switch", "match", "case", "default",
        "Initialize_Heaven", "Annotation", "extern",
    };
    return kws;
}

inline const std::unordered_set<std::string>& get_builtin_operators() {
    static const std::unordered_set<std::string> ops = {
        "print", "println",
        "plus", "minus", "mul", "div", "mod",
        "eq", "ne", "lt", "gt", "le", "ge",
        "and", "or", "not",
        "sin", "cos", "tan", "sqrt", "pow",
        "abs", "floor", "ceil", "min", "max",
        "str_len", "str_concat", "str_eq", "substr",
        "index_of", "char_at", "int_to_str",
        "read_line", "write_file", "read_file",
    };
    return ops;
}

} // namespace parser
