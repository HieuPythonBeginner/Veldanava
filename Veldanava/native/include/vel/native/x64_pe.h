#pragma once
// Ghi file PE32+ (Windows x64) trực tiếp từ machine code, không cần linker ngoài.
// Bố cục: một section ".veld" (RWX) tại RVA 0x1000 gồm: bảng import (IDT/ILT/IAT, tên hàm)
// rồi đến code, rồi vùng BSS (chỉ có kích thước ảo, loader điền 0).
// Mọi lệnh gọi hàm Windows là `call qword [rip+slot]` qua IAT; PeExtRef ghi vị trí disp32 đó.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vel::native {

// Vị trí disp32 trong code cần vá để trỏ tới ô IAT thứ `slot` của DLL duy nhất.
struct PeExtRef {
    std::size_t at;
    std::size_t slot;
};

inline std::vector<std::uint8_t> build_pe_x64(std::vector<std::uint8_t> code, const std::vector<PeExtRef>& refs,
                                              const std::string& dll, const std::vector<std::string>& funcs,
                                              std::size_t entry_off, std::uint64_t bss_size) {
    constexpr std::uint32_t kSecRva = 0x1000;
    constexpr std::uint32_t kFileAlign = 0x200;
    constexpr std::uint32_t kSecAlign = 0x1000;
    constexpr std::uint64_t kImageBase = 0x140000000ULL;
    auto align = [](std::uint64_t v, std::uint64_t a) { return (v + a - 1) / a * a; };

    const std::size_t n = funcs.size();
    if (n == 0) throw std::runtime_error("pe: không có hàm import");

    // --- Bố cục bảng import (offset trong section) ---
    const std::size_t off_idt = 0;
    const std::size_t idt_size = 20 * 2;              // một descriptor + descriptor rỗng
    const std::size_t off_ilt = off_idt + idt_size;   // đã căn 8
    const std::size_t thunk_size = 8 * (n + 1);
    const std::size_t off_iat = off_ilt + thunk_size;
    std::size_t cur = off_iat + thunk_size;
    std::vector<std::size_t> hn_off(n);
    for (std::size_t i = 0; i < n; ++i) {
        hn_off[i] = cur;
        cur += 2 + funcs[i].size() + 1;               // hint(2) + tên + NUL
        if (cur % 2) ++cur;
    }
    const std::size_t off_dll = cur;
    cur += dll.size() + 1;
    const std::size_t import_size = static_cast<std::size_t>(align(cur, 16));
    const std::size_t code_off = import_size;         // code nằm ngay sau bảng import

    std::vector<std::uint8_t> sec(import_size, 0);
    auto put = [&sec](std::size_t off, std::uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) sec[off + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    const std::uint64_t S = kSecRva;
    // IDT[0]
    put(off_idt + 0, S + off_ilt, 4);    // OriginalFirstThunk
    put(off_idt + 4, 0, 4);              // TimeDateStamp
    put(off_idt + 8, 0, 4);              // ForwarderChain
    put(off_idt + 12, S + off_dll, 4);   // Name
    put(off_idt + 16, S + off_iat, 4);   // FirstThunk
    for (std::size_t i = 0; i < n; ++i) {
        put(off_ilt + 8 * i, S + hn_off[i], 8);
        put(off_iat + 8 * i, S + hn_off[i], 8);
        put(hn_off[i], 0, 2);            // hint
        for (std::size_t k = 0; k < funcs[i].size(); ++k) sec[hn_off[i] + 2 + k] = static_cast<std::uint8_t>(funcs[i][k]);
    }
    for (std::size_t k = 0; k < dll.size(); ++k) sec[off_dll + k] = static_cast<std::uint8_t>(dll[k]);

    // --- Vá các lệnh gọi IAT trong code ---
    const std::uint64_t code_rva = S + code_off;
    for (const PeExtRef& r : refs) {
        if (r.slot >= n) throw std::runtime_error("pe: ô IAT ngoài phạm vi");
        if (r.at + 4 > code.size()) throw std::runtime_error("pe: vị trí vá ngoài code");
        std::uint64_t target = S + off_iat + 8 * r.slot;
        std::uint64_t field_rva = code_rva + r.at;
        auto rel = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(field_rva + 4);
        auto v = static_cast<std::uint32_t>(static_cast<std::int32_t>(rel));
        for (int i = 0; i < 4; ++i) code[r.at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }

    // --- Kích thước section ---
    const std::uint64_t raw_code = import_size + code.size();
    const std::uint64_t raw_size = align(raw_code, kFileAlign);
    const std::uint64_t vsize = raw_code + bss_size;
    const std::uint64_t image_size = kSecRva + align(vsize, kSecAlign);
    const std::uint64_t entry_rva = code_rva + entry_off;

    std::vector<std::uint8_t> f(kFileAlign, 0);  // header được căn tới FileAlignment
    auto hput = [&f](std::size_t off, std::uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) f[off + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    // DOS header
    f[0] = 'M';
    f[1] = 'Z';
    hput(0x3C, 0x40, 4);                 // e_lfanew
    // PE signature + COFF header
    const std::size_t pe = 0x40;
    f[pe] = 'P';
    f[pe + 1] = 'E';
    hput(pe + 4, 0x8664, 2);             // Machine = AMD64
    hput(pe + 6, 1, 2);                  // NumberOfSections
    hput(pe + 8, 0, 4);                  // TimeDateStamp
    hput(pe + 12, 0, 4);                 // PointerToSymbolTable
    hput(pe + 16, 0, 4);                 // NumberOfSymbols
    hput(pe + 20, 240, 2);               // SizeOfOptionalHeader (PE32+)
    hput(pe + 22, 0x0023, 2);            // EXECUTABLE_IMAGE | RELOCS_STRIPPED | LARGE_ADDRESS_AWARE
    // Optional header PE32+
    const std::size_t opt = pe + 24;
    hput(opt + 0, 0x20B, 2);             // Magic
    f[opt + 2] = 1;                      // MajorLinkerVersion
    hput(opt + 4, raw_size, 4);          // SizeOfCode
    hput(opt + 8, raw_size, 4);          // SizeOfInitializedData
    hput(opt + 12, bss_size, 4);         // SizeOfUninitializedData
    hput(opt + 16, entry_rva, 4);        // AddressOfEntryPoint
    hput(opt + 20, kSecRva, 4);          // BaseOfCode
    hput(opt + 24, kImageBase, 8);       // ImageBase
    hput(opt + 32, kSecAlign, 4);        // SectionAlignment
    hput(opt + 36, kFileAlign, 4);       // FileAlignment
    hput(opt + 40, 6, 2);                // MajorOperatingSystemVersion
    hput(opt + 48, 6, 2);                // MajorSubsystemVersion
    hput(opt + 56, image_size, 4);       // SizeOfImage
    hput(opt + 60, kFileAlign, 4);       // SizeOfHeaders
    hput(opt + 68, 3, 2);                // Subsystem = WINDOWS_CUI
    hput(opt + 70, 0x8100, 2);           // NX_COMPAT | TERMINAL_SERVER_AWARE (không ASLR: không có bảng reloc)
    hput(opt + 72, 0x100000, 8);         // SizeOfStackReserve
    hput(opt + 80, 0x1000, 8);           // SizeOfStackCommit
    hput(opt + 88, 0x100000, 8);         // SizeOfHeapReserve
    hput(opt + 96, 0x1000, 8);           // SizeOfHeapCommit
    hput(opt + 108, 16, 4);              // NumberOfRvaAndSizes
    const std::size_t dd = opt + 112;    // data directories
    hput(dd + 1 * 8, S + off_idt, 4);    // Import Table
    hput(dd + 1 * 8 + 4, idt_size, 4);
    hput(dd + 12 * 8, S + off_iat, 4);   // Import Address Table
    hput(dd + 12 * 8 + 4, thunk_size, 4);
    // Bảng section (ngay sau optional header)
    const std::size_t sh = opt + 240;
    const char name[8] = {'.', 'v', 'e', 'l', 'd', 0, 0, 0};
    for (int i = 0; i < 8; ++i) f[sh + i] = static_cast<std::uint8_t>(name[i]);
    hput(sh + 8, vsize, 4);              // VirtualSize
    hput(sh + 12, kSecRva, 4);           // VirtualAddress
    hput(sh + 16, raw_size, 4);          // SizeOfRawData
    hput(sh + 20, kFileAlign, 4);        // PointerToRawData
    hput(sh + 36, 0xE0000060, 4);        // CODE | INITIALIZED_DATA | EXECUTE | READ | WRITE

    // Dữ liệu section: bảng import + code, phần còn lại của raw là 0 (BSS nằm ngoài raw).
    f.resize(kFileAlign + raw_size, 0);
    std::copy(sec.begin(), sec.end(), f.begin() + kFileAlign);
    std::copy(code.begin(), code.end(), f.begin() + kFileAlign + code_off);
    return f;
}

}  // namespace vel::native
