#pragma once
// Ghi file PE32+ (Windows x64) trực tiếp từ machine code, không cần linker ngoài.
// Ba section, không section nào vừa ghi được vừa thực thi được (W^X):
//   .idata (RW)  RVA 0x1000: bảng import (IDT/ILT/IAT, tên hàm, tên DLL).
//   .text  (RX)  ngay sau .idata, RVA bội của 0x1000: code.
//   .bss   (RW)  ngay sau .text: biến toàn cục, chỉ có kích thước ảo, loader điền 0.
// Điều kiện: code phải dài bội của 0x1000 (đã đệm lúc sinh mã) để .bss bắt đầu đúng ngay sau code;
// codegen tính sẵn độ lệch rip-relative tới BSS theo bố cục này.
// Mọi lệnh gọi hàm Windows là `call qword [rip+slot]` qua IAT; PeExtRef ghi vị trí disp32 đó.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vel::native {

// Vị trí disp32 trong code cần vá để trỏ tới ô IAT thứ `slot` (slot = chỉ số trong danh sách import).
struct PeExtRef {
    std::size_t at;
    std::size_t slot;
};

// Một hàm import: DLL nào cung cấp và tên hàm. Slot i của bảng IAT là imports[i].
struct PeImport {
    std::string dll;
    std::string func;
};

inline std::vector<std::uint8_t> build_pe_x64(std::vector<std::uint8_t> code, const std::vector<PeExtRef>& refs,
                                              const std::vector<PeImport>& imports, std::size_t entry_off,
                                              std::uint64_t bss_size) {
    constexpr std::uint32_t kIdataRva = 0x1000;
    constexpr std::uint32_t kFileAlign = 0x200;
    constexpr std::uint32_t kSecAlign = 0x1000;
    constexpr std::uint64_t kImageBase = 0x140000000ULL;
    constexpr std::uint32_t kCharIdata = 0xC0000040;  // INITIALIZED_DATA | READ | WRITE (IAT được loader ghi)
    constexpr std::uint32_t kCharText = 0x60000020;   // CODE | EXECUTE | READ
    constexpr std::uint32_t kCharBss = 0xC0000080;    // UNINITIALIZED_DATA | READ | WRITE
    auto align = [](std::uint64_t v, std::uint64_t a) { return (v + a - 1) / a * a; };

    if (code.size() % kSecAlign != 0) throw std::runtime_error("pe: code phải dài bội của 0x1000 (BSS nằm ngay sau code)");
    const std::size_t n = imports.size();
    if (n == 0) throw std::runtime_error("pe: không có hàm import");

    // --- Nhóm theo DLL (theo thứ tự xuất hiện đầu tiên). Mỗi DLL có một descriptor trong IDT. ---
    std::vector<std::string> dlls;
    std::vector<std::vector<std::size_t>> group;  // group[g] = các slot của DLL g, theo thứ tự slot
    for (std::size_t i = 0; i < n; ++i) {
        if (imports[i].dll.empty()) throw std::runtime_error("pe: hàm '" + imports[i].func + "' chưa có DLL");
        std::size_t g = 0;
        while (g < dlls.size() && dlls[g] != imports[i].dll) ++g;
        if (g == dlls.size()) {
            dlls.push_back(imports[i].dll);
            group.emplace_back();
        }
        group[g].push_back(i);
    }
    const std::size_t G = dlls.size();

    // --- Bố cục bảng import (offset trong .idata) ---
    // IDT (G descriptor + 1 rỗng), rồi với mỗi DLL: ILT và IAT (k+1 thunk, thunk cuối bằng 0),
    // rồi tên hàm (hint + tên + NUL), rồi tên các DLL.
    const std::size_t off_idt = 0;
    const std::size_t idt_size = 20 * (G + 1);
    std::size_t cur = idt_size;
    std::vector<std::size_t> ilt_off(G), iat_off(G);
    for (std::size_t g = 0; g < G; ++g) {
        cur = align(cur, 8);
        const std::size_t thunks = 8 * (group[g].size() + 1);
        ilt_off[g] = cur;
        cur += thunks;
        iat_off[g] = cur;
        cur += thunks;
    }
    std::vector<std::size_t> hn_off(n);
    for (std::size_t g = 0; g < G; ++g) {
        for (std::size_t slot : group[g]) {
            hn_off[slot] = cur;
            cur += 2 + imports[slot].func.size() + 1;  // hint(2) + tên + NUL
            if (cur % 2) ++cur;
        }
    }
    std::vector<std::size_t> name_off(G);
    for (std::size_t g = 0; g < G; ++g) {
        name_off[g] = cur;
        cur += dlls[g].size() + 1;
    }
    const std::size_t import_size = static_cast<std::size_t>(align(cur, 16));

    std::vector<std::uint8_t> idata(import_size, 0);
    auto put = [&idata](std::size_t off, std::uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) idata[off + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    const std::uint64_t S = kIdataRva;
    std::vector<std::uint64_t> slot_iat(n, 0);  // RVA của ô IAT cho từng slot
    for (std::size_t g = 0; g < G; ++g) {
        const std::size_t d = off_idt + 20 * g;
        put(d + 0, S + ilt_off[g], 4);    // OriginalFirstThunk
        put(d + 4, 0, 4);                 // TimeDateStamp
        put(d + 8, 0, 4);                 // ForwarderChain
        put(d + 12, S + name_off[g], 4);  // Name
        put(d + 16, S + iat_off[g], 4);   // FirstThunk
        for (std::size_t j = 0; j < group[g].size(); ++j) {
            const std::size_t slot = group[g][j];
            put(ilt_off[g] + 8 * j, S + hn_off[slot], 8);
            put(iat_off[g] + 8 * j, S + hn_off[slot], 8);
            put(hn_off[slot], 0, 2);  // hint
            const std::string& fn = imports[slot].func;
            for (std::size_t k = 0; k < fn.size(); ++k) idata[hn_off[slot] + 2 + k] = static_cast<std::uint8_t>(fn[k]);
            slot_iat[slot] = S + iat_off[g] + 8 * j;
        }
        for (std::size_t k = 0; k < dlls[g].size(); ++k) idata[name_off[g] + k] = static_cast<std::uint8_t>(dlls[g][k]);
    }
    // Thư mục IAT trỏ tới IAT của DLL đầu tiên (loader dùng IDT để nạp; thư mục này chỉ để tham khảo).
    const std::uint64_t dir_iat_rva = S + iat_off[0];
    const std::uint64_t dir_iat_size = 8 * (group[0].size() + 1);

    // --- Bố cục section ---
    const std::uint64_t text_rva = S + align(import_size, kSecAlign);
    const std::uint64_t bss_rva = text_rva + code.size();  // BSS ngay sau code (đã đệm tới bội 0x1000)
    const std::uint64_t entry_rva = text_rva + entry_off;

    // --- Vá các lệnh gọi IAT trong code ---
    for (const PeExtRef& r : refs) {
        if (r.slot >= n) throw std::runtime_error("pe: ô IAT ngoài phạm vi");
        if (r.at + 4 > code.size()) throw std::runtime_error("pe: vị trí vá ngoài code");
        std::uint64_t target = slot_iat[r.slot];
        std::uint64_t field_rva = text_rva + r.at;
        auto rel = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(field_rva + 4);
        auto v = static_cast<std::uint32_t>(static_cast<std::int32_t>(rel));
        for (int i = 0; i < 4; ++i) code[r.at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    }
    // Phần đuôi toàn 0 không cần lưu trong file: loader điền 0 cho phần còn lại của VirtualSize.
    std::size_t code_raw_len = code.size();
    while (code_raw_len > 0 && code[code_raw_len - 1] == 0) --code_raw_len;

    const std::uint64_t idata_raw = align(import_size, kFileAlign);
    const std::uint64_t text_raw = align(code_raw_len, kFileAlign);
    const std::uint64_t image_size = align(bss_rva + bss_size, kSecAlign);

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
    hput(pe + 6, 3, 2);                  // NumberOfSections: .idata, .text, .bss
    hput(pe + 8, 0, 4);                  // TimeDateStamp
    hput(pe + 12, 0, 4);                 // PointerToSymbolTable
    hput(pe + 16, 0, 4);                 // NumberOfSymbols
    hput(pe + 20, 240, 2);               // SizeOfOptionalHeader (PE32+)
    hput(pe + 22, 0x0023, 2);            // EXECUTABLE_IMAGE | RELOCS_STRIPPED | LARGE_ADDRESS_AWARE
    // Optional header PE32+
    const std::size_t opt = pe + 24;
    hput(opt + 0, 0x20B, 2);             // Magic
    f[opt + 2] = 1;                      // MajorLinkerVersion
    hput(opt + 4, text_raw, 4);          // SizeOfCode
    hput(opt + 8, idata_raw, 4);         // SizeOfInitializedData
    hput(opt + 12, bss_size, 4);         // SizeOfUninitializedData
    hput(opt + 16, entry_rva, 4);        // AddressOfEntryPoint
    hput(opt + 20, text_rva, 4);         // BaseOfCode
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
    hput(dd + 12 * 8, dir_iat_rva, 4);   // Import Address Table (IAT của DLL đầu tiên)
    hput(dd + 12 * 8 + 4, dir_iat_size, 4);
    // Bảng section (ngay sau optional header)
    const std::size_t sh = opt + 240;
    auto put_section = [&](std::size_t i, const std::string& name, std::uint64_t vsize, std::uint64_t rva,
                           std::uint64_t rawsize, std::uint64_t rawptr, std::uint32_t chars) {
        const std::size_t at = sh + 40 * i;
        for (std::size_t k = 0; k < 8; ++k) f[at + k] = k < name.size() ? static_cast<std::uint8_t>(name[k]) : 0;
        hput(at + 8, vsize, 4);          // VirtualSize
        hput(at + 12, rva, 4);           // VirtualAddress
        hput(at + 16, rawsize, 4);       // SizeOfRawData
        hput(at + 20, rawptr, 4);        // PointerToRawData
        hput(at + 36, chars, 4);         // Characteristics
    };
    const std::uint64_t idata_off = kFileAlign;
    const std::uint64_t text_off = idata_off + idata_raw;
    put_section(0, ".idata", import_size, S, idata_raw, idata_off, kCharIdata);
    put_section(1, ".text", code.size(), text_rva, text_raw, text_off, kCharText);
    put_section(2, ".bss", bss_size, bss_rva, 0, 0, kCharBss);

    // Dữ liệu section: .idata và phần code có nội dung; phần còn lại của .text và toàn bộ .bss là 0 ảo.
    f.resize(text_off + text_raw, 0);
    std::copy(idata.begin(), idata.end(), f.begin() + idata_off);
    std::copy(code.begin(), code.begin() + code_raw_len, f.begin() + text_off);
    return f;
}

}  // namespace vel::native
