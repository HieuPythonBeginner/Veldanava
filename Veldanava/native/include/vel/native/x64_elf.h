#pragma once
// Bộ sinh machine code x86-64 và ghi file ELF64 (Linux) trực tiếp, không cần assembler/linker ngoài.
// Đây là nền để các ngôn ngữ Veldanava biên dịch thẳng ra file thực thi.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace vel::native {

enum class Reg : std::uint8_t { RAX = 0, RCX = 1, RDX = 2, RBX = 3, RSP = 4, RBP = 5, RSI = 6, RDI = 7 };

class X64Emitter {
public:
    std::vector<std::uint8_t> code;

    // mov r64, imm32 (có dấu mở rộng): REX.W C7 /0
    void mov_imm(Reg r, std::uint32_t v) {
        byte(0x48);
        byte(0xC7);
        byte(0xC0 | static_cast<std::uint8_t>(r));
        imm32(v);
    }

    // lea r64, [rip + disp32]: REX.W 8D /r. Trả về vị trí disp32 để vá sau.
    std::size_t lea_rip(Reg r) {
        byte(0x48);
        byte(0x8D);
        byte(0x05 | (static_cast<std::uint8_t>(r) << 3));
        std::size_t pos = code.size();
        imm32(0);
        return pos;
    }

    // Vá disp32 tại `disp_pos` để trỏ tới `target` (đều là offset trong code).
    void patch_rel32(std::size_t disp_pos, std::size_t target) {
        auto rel = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(disp_pos + 4);
        auto v = static_cast<std::uint32_t>(static_cast<std::int32_t>(rel));
        for (int i = 0; i < 4; ++i) code[disp_pos + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }

    void syscall() {
        byte(0x0F);
        byte(0x05);
    }

    void append(const std::vector<std::uint8_t>& data) { code.insert(code.end(), data.begin(), data.end()); }

private:
    void byte(std::uint8_t b) { code.push_back(b); }
    void imm32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) byte(static_cast<std::uint8_t>(v >> (8 * i)));
    }
};

// Tạo file ELF64 tĩnh, một segment LOAD (R+X), entry ngay sau header.
// bss_size > 0: thêm vùng biến toàn cục đã khởi tạo bằng 0 sau dữ liệu (segment RWX).
inline std::vector<std::uint8_t> build_elf_x64(const std::vector<std::uint8_t>& code,
                                               std::uint64_t base = 0x400000,
                                               std::uint64_t bss_size = 0) {
    constexpr std::size_t hdr = 64 + 56;  // ELF header + 1 program header
    std::vector<std::uint8_t> f(hdr, 0);
    auto put = [&f](std::size_t off, std::uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) f[off + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    f[0] = 0x7F;
    f[1] = 'E';
    f[2] = 'L';
    f[3] = 'F';
    f[4] = 2;  // ELFCLASS64
    f[5] = 1;  // little endian
    f[6] = 1;  // version
    put(16, 2, 2);            // e_type = ET_EXEC
    put(18, 0x3E, 2);         // e_machine = x86-64
    put(20, 1, 4);            // e_version
    put(24, base + hdr, 8);   // e_entry
    put(32, 64, 8);           // e_phoff
    put(40, 0, 8);            // e_shoff
    put(48, 0, 4);            // e_flags
    put(52, 64, 2);           // e_ehsize
    put(54, 56, 2);           // e_phentsize
    put(56, 1, 2);            // e_phnum
    put(58, 64, 2);           // e_shentsize
    // Program header tại offset 64
    put(64, 1, 4);            // p_type = PT_LOAD
    put(68, bss_size ? 7 : 5, 4);  // p_flags = R|X (hoặc R|W|X nếu có bss)
    put(72, 0, 8);            // p_offset
    put(80, base, 8);         // p_vaddr
    put(88, base, 8);         // p_paddr
    const std::uint64_t total = hdr + code.size();
    put(96, total, 8);        // p_filesz
    put(104, total + bss_size, 8);  // p_memsz (phần thừa so với filesz được kernel điền 0)
    put(112, 0x1000, 8);      // p_align
    for (std::uint8_t b : code) f.push_back(b);
    return f;
}

inline void write_executable(const std::filesystem::path& path, const std::vector<std::uint8_t>& image) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("write_executable: cannot open " + path.string());
    out.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    out.close();
    std::filesystem::permissions(path,
                                 std::filesystem::perms::owner_all | std::filesystem::perms::group_read |
                                     std::filesystem::perms::group_exec | std::filesystem::perms::others_read |
                                     std::filesystem::perms::others_exec,
                                 std::filesystem::perm_options::replace);
}

}  // namespace vel::native
