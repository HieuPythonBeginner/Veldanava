#pragma once
// Biên dịch native: sinh machine code x86-64 trực tiếp từ AST và ghi file ELF (Linux).
// Không dùng assembler hay linker ngoài. Chỉ hỗ trợ một tập con của Veldanava;
// gặp cấu trúc chưa hỗ trợ thì ném std::runtime_error kèm dòng lỗi.

#include <filesystem>

#include "frontend/ast/ast.h"

namespace native {

// Ghi file thực thi ra out_path. Chương trình phải đã qua parser, ownership và typechecker.
void compile_to_elf(ast::ProgramNode* program, const std::filesystem::path& out_path);

}  // namespace native
