#pragma once
// Biên dịch native: sinh machine code x86-64 trực tiếp từ AST và ghi file ELF (Linux).
// Không dùng assembler hay linker ngoài. Chỉ hỗ trợ một tập con của Veldanava;
// gặp cấu trúc chưa hỗ trợ thì ném std::runtime_error kèm dòng lỗi.

#include <filesystem>
#include <string>

#include "frontend/ast/ast.h"

namespace native {

// Hệ đích của bản native: LinuxX64 (ELF), BareMetalX64 (ELF, console qua serial COM1),
// WindowsX64 (PE32+, kernel32). Builtin đối số dòng lệnh chỉ có trên LinuxX64; builtin file
// có trên LinuxX64 và WindowsX64, không có trên BareMetalX64 (xem docs/design/platforms.md).
enum class Target { LinuxX64, BareMetalX64, WindowsX64 };

// Đọc tên hệ đích: "linux-x64", "baremetal-x64", "windows-x64". Trả false nếu tên không hợp lệ.
bool parse_target(const std::string& name, Target& out);

// Ghi file thực thi ra out_path. Chương trình phải đã qua parser, ownership và typechecker.
// Ném std::runtime_error nếu chương trình dùng cấu trúc không hỗ trợ trên hệ đích.
void compile_to_elf(ast::ProgramNode* program, const std::filesystem::path& out_path,
                    Target target = Target::LinuxX64);

}  // namespace native
