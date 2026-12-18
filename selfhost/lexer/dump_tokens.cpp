// Trình in token chuẩn để đối chiếu với lexer viết bằng Veldanava (selfhost/lexer/lexer.veldanava).
// Dùng lexer.cpp của trình biên dịch C++. Mỗi token in 3 dòng: mã loại, dòng, cột.
// Lỗi (ngoại lệ) thoát với mã 2, giống lexer Veldanava.
#include "lexer.h"
#include <cstdio>
#include <exception>
#include <fstream>
#include <sstream>

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    try {
        auto toks = lexer::tokenize(ss.str());
        for (const auto& t : toks) {
            std::printf("%d\n%d\n%d\n", static_cast<int>(t.type), t.line, t.col);
        }
    } catch (const std::exception&) {
        return 2;
    }
    return 0;
}
