#pragma once
#include <stdexcept>
#include <string>

namespace diag {

class CompileError : public std::runtime_error {
public:
    CompileError(const std::string& msg, int line = 0, int col = 0)
        : std::runtime_error(format(msg, line, col)), line_(line), col_(col) {}

    int line() const { return line_; }
    int col() const { return col_; }

private:
    int line_;
    int col_;

    static std::string format(const std::string& msg, int line, int col) {
        if (line <= 0) return msg;
        return "[" + std::to_string(line) + ":" + std::to_string(col) + "] " + msg;
    }
};

} // namespace diag
