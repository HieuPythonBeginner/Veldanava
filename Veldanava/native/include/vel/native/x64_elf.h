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

// ELF64 động (Linux x86-64) cho lời gọi hàm C qua libc/libm (extern/foreign).
// Bố cục (một PT_LOAD RWX, địa chỉ = base + offset trong file):
//   ELF header | phdr (INTERP, LOAD, DYNAMIC, GNU_STACK) | interp | .dynsym | .dynstr | .hash
//   | .rela.dyn (GLOB_DAT vào GOT) | .dynamic | GOT | code (gồm dữ liệu) | BSS (memsz).
// call_at[i]: vị trí disp32 trong `code` của lệnh `call [rip+GOT[call_slot[i]]]` cần vá.
// Mọi tham chiếu trong code là tương đối nên đặt bảng động trước code không ảnh hưởng.
inline std::vector<std::uint8_t> build_elf_x64_dyn(const std::vector<std::uint8_t>& code,
                                                   std::uint64_t base,
                                                   std::uint64_t bss_size,
                                                   const std::vector<std::pair<std::size_t, std::size_t>>& calls,
                                                   const std::vector<std::string>& imports,
                                                   const std::vector<std::string>& needed) {
    auto al = [](std::size_t x, std::size_t a) { return (x + a - 1) / a * a; };
    constexpr std::size_t kPhnum = 4;
    const std::size_t hdr_sz = 64 + 56 * kPhnum;
    const std::string interp = "/lib64/ld-linux-x86-64.so.2";
    std::string dynstr(1, '\0');
    auto add_str = [&dynstr](const std::string& x) {
        std::size_t off = dynstr.size();
        dynstr += x;
        dynstr.push_back('\0');
        return off;
    };
    std::vector<std::size_t> need_off;
    for (const auto& l : needed) need_off.push_back(add_str(l));
    std::vector<std::size_t> name_off;
    for (const auto& n : imports) name_off.push_back(add_str(n));
    const std::size_t nsym = imports.size() + 1;

    const std::size_t off_interp = hdr_sz;
    const std::size_t size_interp = interp.size() + 1;
    const std::size_t off_dynsym = al(off_interp + size_interp, 8);
    const std::size_t off_dynstr = off_dynsym + 24 * nsym;
    const std::size_t off_hash = al(off_dynstr + dynstr.size(), 8);
    const std::size_t size_hash = 4 * (2 + 1 + nsym);
    const std::size_t off_rela = al(off_hash + size_hash, 8);
    const std::size_t size_rela = 24 * imports.size();
    const std::size_t dyn_count = needed.size() + 9;
    const std::size_t off_dyn = al(off_rela + size_rela, 8);
    const std::size_t size_dyn = 16 * dyn_count;
    const std::size_t off_got = al(off_dyn + size_dyn, 8);
    const std::size_t size_got = 8 * imports.size();
    const std::size_t off_code = al(off_got + size_got, 16);
    const std::size_t total = off_code + code.size();

    std::vector<std::uint8_t> f(total, 0);
    auto put = [&f](std::size_t off, std::uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) f[off + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    // ELF header
    f[0] = 0x7F; f[1] = 'E'; f[2] = 'L'; f[3] = 'F';
    f[4] = 2; f[5] = 1; f[6] = 1;
    put(16, 2, 2);                       // ET_EXEC
    put(18, 0x3E, 2);                    // x86-64
    put(20, 1, 4);
    put(24, base + off_code, 8);         // e_entry = đầu code
    put(32, 64, 8);                      // e_phoff
    put(52, 64, 2);
    put(54, 56, 2);
    put(56, kPhnum, 2);
    put(58, 64, 2);
    // Program headers
    auto phdr = [&](std::size_t i, std::uint64_t type, std::uint64_t flags, std::uint64_t off, std::uint64_t filesz,
                    std::uint64_t memsz, std::uint64_t align) {
        std::size_t p0 = 64 + 56 * i;
        put(p0, type, 4);
        put(p0 + 4, flags, 4);
        put(p0 + 8, off, 8);
        put(p0 + 16, base + off, 8);
        put(p0 + 24, base + off, 8);
        put(p0 + 32, filesz, 8);
        put(p0 + 40, memsz, 8);
        put(p0 + 48, align, 8);
    };
    phdr(0, 3, 4, off_interp, size_interp, size_interp, 1);                          // PT_INTERP
    phdr(1, 1, 7, 0, total, total + bss_size, 0x1000);                               // PT_LOAD RWX
    phdr(2, 2, 6, off_dyn, size_dyn, size_dyn, 8);                                   // PT_DYNAMIC
    phdr(3, 0x6474e551, 6, 0, 0, 0, 16);                                             // PT_GNU_STACK
    for (std::size_t i = 0; i < interp.size(); ++i) f[off_interp + i] = static_cast<std::uint8_t>(interp[i]);
    // .dynsym (entry 0 = null); mọi symbol là hàm toàn cục chưa định nghĩa
    for (std::size_t i = 0; i < imports.size(); ++i) {
        std::size_t e = off_dynsym + 24 * (i + 1);
        put(e, name_off[i], 4);
        f[e + 4] = 0x12;                 // STB_GLOBAL | STT_FUNC
        f[e + 5] = 0;
        put(e + 6, 0, 2);                // SHN_UNDEF
    }
    for (std::size_t i = 0; i < dynstr.size(); ++i) f[off_dynstr + i] = static_cast<std::uint8_t>(dynstr[i]);
    // .hash (DT_HASH): 1 bucket rỗng, chuỗi toàn 0
    put(off_hash, 1, 4);
    put(off_hash + 4, nsym, 4);
    // .rela.dyn: GOT[i] = địa chỉ symbol i+1
    for (std::size_t i = 0; i < imports.size(); ++i) {
        std::size_t r = off_rela + 24 * i;
        put(r, base + off_got + 8 * i, 8);
        put(r + 8, ((static_cast<std::uint64_t>(i + 1)) << 32) | 6u, 8);  // R_X86_64_GLOB_DAT
        put(r + 16, 0, 8);
    }
    // .dynamic
    std::size_t d = off_dyn;
    auto dent = [&](std::uint64_t tag, std::uint64_t val) {
        put(d, tag, 8);
        put(d + 8, val, 8);
        d += 16;
    };
    for (std::size_t o : need_off) dent(1, o);                       // DT_NEEDED
    dent(4, base + off_hash);                                        // DT_HASH
    dent(5, base + off_dynstr);                                      // DT_STRTAB
    dent(6, base + off_dynsym);                                      // DT_SYMTAB
    dent(10, dynstr.size());                                         // DT_STRSZ
    dent(11, 24);                                                    // DT_SYMENT
    dent(7, base + off_rela);                                        // DT_RELA
    dent(8, size_rela);                                              // DT_RELASZ
    dent(9, 24);                                                     // DT_RELAENT
    dent(0, 0);                                                      // DT_NULL
    // GOT: ld.so điền địa chỉ lúc tải (đã được RELA ở trên)
    // Code
    for (std::size_t i = 0; i < code.size(); ++i) f[off_code + i] = code[i];
    // Vá disp32 của các lệnh call [rip+GOT]
    for (const auto& c : calls) {
        std::uint64_t got_va = base + off_got + 8 * c.second;
        std::uint64_t next_va = base + off_code + c.first + 4;
        put(off_code + c.first, static_cast<std::uint64_t>(static_cast<std::int64_t>(got_va) - static_cast<std::int64_t>(next_va)), 4);
    }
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
