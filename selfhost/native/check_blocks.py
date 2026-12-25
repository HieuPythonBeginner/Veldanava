#!/usr/bin/env python3
"""Đối chiếu từng khối của bộ sinh mã native Veldanava với C++ (từng byte).

Khối hiện có:
  asm  – bộ mã hóa Asm (cg_asm.veldanava) so với class Asm của native_codegen.cpp.
  rt   – toàn bộ runtime (cg_rt.veldanava, 11 routine) so với các emit_* của Gen.

Phía C++: trích nguyên văn đoạn mã từ native_codegen.cpp, biên dịch bằng g++ và chạy.
Phía Veldanava: ghép các tệp, biên dịch bằng `veldanc --native`, chạy nhị phân.
Lệnh sinh Veldanava (sanction) được tự bổ sung theo thông báo "is not sanctioned".

Cách dùng (từ gốc repo):
  VELDANC=/đường/veldanc python3 selfhost/native/check_blocks.py [asm|rt ...]
Cần g++ và VELDANC. Thoát 0 nếu mọi khối khớp.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
CPP_SRC = ROOT / "Veldanava" / "compiler" / "src" / "backend" / "native" / "native_codegen.cpp"
TC_GEN = ROOT / "selfhost" / "typechecker" / "tc_gen.veldanava"
TC_TEXT = ROOT / "selfhost" / "typechecker" / "tc_text.veldanava"

EXTRA_SANC = [
    "revelation();", "revelation<->inscribe_heap();", "revelation<->read_archive();",
    "revelation<->inscribe_archive();", "genesis_memory();", "akashic_write();", "akashic_read();",
    "bare_genesis();", "primordial_release();", "chain<->rune_at();", "chain<->rune_from();", "chain<->cardinality();",
    "chain<->rune_fusion();", "chain<->seek_rune();", "chain<->fragment();", "invocation_arguments();", "invocation_count();",
    "Genesis_Imperium;", "Celestial_Innheritance;", "Omniversal_Providence;", "Existential_Archetype;",
    "unification;", "separation;", "amplification;", "fragmentation;", "modulusesidue;",
    "metatron_and;", "uriel_or;", "sariel_xor;", "celestial_shift;", "inverse_shift;",
]


def tc_chr_only() -> str:
    """Hàm tc_chr (ánh xạ mã ký tự -> chuỗi) lấy từ tc_gen.veldanava; tc_text cần nó."""
    s = TC_GEN.read_text(encoding="utf-8")
    m = re.search(r"^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke tc_chr\(.*?(?=^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke |\Z)", s, re.M | re.S)
    if not m:
        sys.exit("không tìm thấy tc_chr trong tc_gen.veldanava")
    return m.group(0)


def cpp_head() -> str:
    """Đầu tệp C++: CPP_HEAD cộng enum Target (native_codegen.h) và enum Sys (native_codegen.cpp), đọc từ nguồn."""
    src = CPP_SRC.read_text(encoding="utf-8").splitlines()
    sys_line = next(l for l in src if l.startswith("enum class Sys"))
    target = "enum class Target { LinuxX64, BareMetalX64, WindowsX64 };"
    return CPP_HEAD.replace("namespace native {\n", "namespace native {\n" + target + "\n" + sys_line + "\n", 1)


def cpp_asm_class() -> str:
    lines = CPP_SRC.read_text(encoding="utf-8").split("\n")
    s = next(i for i, l in enumerate(lines) if l.startswith("class Asm {"))
    e = next(i for i in range(s, len(lines)) if lines[i] == "};")
    return "\n".join(lines[s:e + 1])


def cpp_runtime() -> str:
    lines = CPP_SRC.read_text(encoding="utf-8").split("\n")
    s = next(i for i, l in enumerate(lines) if "// ------------------------------------------------------- runtime ----" in l)
    e = next(i for i in range(s, len(lines)) if lines[i] == "};")  # hết class Gen
    return "\n".join(lines[s + 1:e])


CPP_HELPERS = r'''
    // Thành viên của Gen mà đoạn runtime dùng (bản gốc ở native_codegen.cpp: Gen 'Lớp OS' và trường bare_*).
    Target target_ = Target::LinuxX64;
    long bare_heap_ptr_ = 0, bare_heap_base_ = 0, bare_heap_end_ = 0, bare_stack_top_ = 0, bare_free_head_ = 0;
    int L_win_argv_ = -1;
    long argv_flag_ = 0, entry_off_ = 0;
    long linux_heap_ptr_ = 0, linux_heap_end_ = 0, linux_hdr_ptr_ = 0, linux_hdr_base_ = 0, linux_hdr_end_ = 0,
         linux_free_head_ = 0;
    int L_print_int_err_ = -1, L_print_uint_ = -1;
    bool ffi_ = false;                       // harness không có extern: emit_exit_flush không sinh byte
    void emit_exit_flush() {}
    void sys_insn(Sys s) { a_.sys_insn(s); }
    void sys_nr(Sys s) { a_.sys_nr(s); }
    void bytes(std::initializer_list<std::uint8_t> bs) { a_.bytes(bs); }
    void test_rax() { bytes({0x48, 0x85, 0xC0}); }
    void die_with(const std::string& msg) {
        std::string full = msg + "\n";
        a_.lea_rsi_data(a_.data_string(full));
        bytes({0xBA});
        a_.imm32(static_cast<std::int32_t>(full.size()));
        a_.jmp(L_die_);
    }
    Asm a_;
    int L_print_int_ = -1, L_raw_alloc_ = -1, L_raw_free_ = -1, L_die_ = -1, L_str_concat_ = -1,
        L_int_to_str_ = -1, L_str_index_ = -1, L_cstr_ = -1, L_pack_ = -1, L_write_all_ = -1, L_read_line_ = -1,
        L_char_from_ = -1;
'''

CPP_HEAD = r'''#include "vel/native/x64_pe.h"
#include <cstdint>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include <initializer_list>
namespace native {
constexpr std::size_t kHeapHead = 0;
constexpr std::size_t kBssSize = 8;
constexpr std::size_t kGlobalsBase = 8;
constexpr std::uint8_t CC_E = 0x4, CC_NE = 0x5, CC_L = 0xC, CC_GE = 0xD, CC_LE = 0xE, CC_G = 0xF;
'''

CPP_ASM_MAIN = r'''
int main() {
    Asm a;
    int l0 = a.new_label(), l1 = a.new_label();
    a.bind(l0);
    a.bytes({0x90, 0x55});
    a.imm32(0x12345678); a.imm32(-2);
    a.imm64(0x0102030405060708LL);
    a.jmp(l1); a.jcc(0x84, l0); a.call(l1);
    std::size_t o1 = a.data_string("hello\\n");
    std::size_t o2 = a.data_string("abc");
    std::size_t o3 = a.data_string("hello\\n");
    a.lea_rax_data(o1); a.lea_rsi_data(o2);
    a.write_stdout(o1, 6); a.write_stdout(o3, 0); a.write_stdout(o2, 3);
    a.rip_bss({0x48, 0x8B, 0x05}, 8); a.rip_bss({0x48, 0x89, 0x3D}, 0);
    a.bind(l1); a.bytes({0xC3});
    a.finish();
    std::FILE* f = std::fopen(OUT, "wb");
    std::fwrite(a.code.data(), 1, a.code.size(), f); std::fclose(f);
    return 0;
}
'''

CPP_RT_MAIN = r'''
int main() {
    Gen g;
    g.L_print_int_ = g.a_.new_label(); g.L_raw_alloc_ = g.a_.new_label(); g.L_raw_free_ = g.a_.new_label();
    g.L_die_ = g.a_.new_label(); g.L_str_concat_ = g.a_.new_label(); g.L_int_to_str_ = g.a_.new_label(); g.L_char_from_ = g.a_.new_label();
    g.L_str_index_ = g.a_.new_label(); g.L_cstr_ = g.a_.new_label(); g.L_pack_ = g.a_.new_label();
    g.L_write_all_ = g.a_.new_label(); g.L_read_line_ = g.a_.new_label();
    // Slot BSS như Gen::run (LinuxX64): 6 ô 8 byte liên tiếp từ kGlobalsBase, theo đúng thứ tự.
    g.linux_heap_ptr_ = 8; g.linux_heap_end_ = 16; g.linux_hdr_ptr_ = 24;
    g.linux_hdr_base_ = 32; g.linux_hdr_end_ = 40; g.linux_free_head_ = 48;
    g.L_print_int_err_ = g.a_.new_label(); g.L_print_uint_ = g.a_.new_label();
    g.emit_print_int(); g.emit_print_uint(); g.emit_raw_alloc(); g.emit_raw_free(); g.emit_die(); g.emit_str_concat();
    g.emit_int_to_str(); g.emit_char_from(); g.emit_str_index(); g.emit_cstr(); g.emit_pack(); g.emit_write_all(); g.emit_read_line();
    g.a_.finish();
    std::FILE* f = std::fopen(OUT, "wb");
    std::fwrite(g.a_.code.data(), 1, g.a_.code.size(), f);
    std::fclose(f);
    return 0;
}
'''


def build_cpp_ref(tmp: Path, name: str, body: str, main_src: str) -> bytes:
    src = tmp / f"{name}.cpp"
    binp = tmp / name
    out = tmp / f"cpp_{name}.bin"
    text = cpp_head() + cpp_asm_class() + "\nstruct Gen {\n" + CPP_HELPERS + body + "\n};\n}\nusing native::Gen;\nusing native::Asm;\n"
    text += main_src.replace("OUT", '"' + str(out) + '"')
    src.write_text(text, encoding="utf-8")
    r = subprocess.run(["g++", "-std=c++17", "-O0", "-I", str(ROOT / "Veldanava" / "native" / "include"), "-o", str(binp), str(src)], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("không biên dịch được harness C++:\n" + r.stderr[:2000])
    subprocess.run([str(binp)], check=True)
    return out.read_bytes()


def build_vel(tmp: Path, name: str, files: list, main_file: Path, veldanc: str) -> bytes:
    """Ghép tệp, tự thêm Sanction cho đến khi biên dịch được, rồi chạy nhị phân và trả về tệp đầu ra."""
    bodies = []
    for f in files:
        bodies.append(Path(f).read_text(encoding="utf-8"))
    bodies.append(main_file.read_text(encoding="utf-8"))
    body = "\n".join(bodies)
    names = re.findall(r"^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke (\w+)\(", body, re.M)
    sanc = list(EXTRA_SANC) + [f"Sanc_invoke {n}();" for n in names if n != "main"]
    prog = tmp / f"{name}.veldanava"
    binp = tmp / f"{name}.bin"
    for _ in range(300):
        head = ("#Pre_Descent Primordial_Regalia\n#Beginning_Eden\nIncorporate revelation;\nIncorporate chain;\n\n"
                "Genesis:\n    establish;\n    verdict;\n    endure;\n    deliverance;\n    invoke;\n;\n\n"
                "Sanction:\n" + "".join("    " + s + "\n" for s in sanc) + ";\n\n")
        prog.write_text(head + body, encoding="utf-8")
        r = subprocess.run([veldanc, str(prog), "--native", "-o", str(binp)], capture_output=True, text=True,
                           timeout=900, cwd=str(ROOT))
        msg = r.stdout + r.stderr
        m = re.search(r"function '([^']+)' is not sanctioned", msg)
        mk = re.search(r"loại biến '(\w+)' chưa được cấp phép", msg)
        ms = re.search(r"phạm vi '(\w+)' chưa được cấp phép", msg)
        if ms and not m and not mk:
            sanc.append(f"{ms.group(1)};")
            continue
        if mk and not m:
            sanc.append(f"{mk.group(1)};")
            continue
        if m:
            sanc.append(f"Sanc_invoke {m.group(1)}();")
            continue
        if r.returncode != 0 or not binp.exists():
            sys.exit(f"[{name}] không biên dịch được:\n{msg[:3000]}")
        break
    else:
        sys.exit(f"[{name}] vượt quá số lần thêm Sanction")
    out_path = tmp / f"vel_{name}.bin"
    r = subprocess.run([str(binp), str(out_path)], capture_output=True, text=True, timeout=600, cwd=str(ROOT))
    if r.returncode != 0 or not out_path.exists():
        sys.exit(f"[{name}] chạy lỗi (mã {r.returncode}):\n{r.stdout[-1000:]}{r.stderr[-1000:]}")
    return out_path.read_bytes()


def first_diff(a: bytes, b: bytes) -> str:
    i = 0
    while i < min(len(a), len(b)) and a[i] == b[i]:
        i += 1
    return f"khác tại byte {i} (C++ {len(a)} byte, Veldanava {len(b)} byte)"


def check_asm(tmp: Path, veldanc: str) -> bool:
    # Harness Asm: chỉ cần class Asm + main, không cần Gen.
    src = tmp / "asm.cpp"
    binp = tmp / "asm_cpp"
    out = tmp / "cpp_asm.bin"
    text = cpp_head() + cpp_asm_class() + "\n}\nusing native::Asm;\n" + CPP_ASM_MAIN.replace("OUT", '"' + str(out) + '"')
    src.write_text(text, encoding="utf-8")
    r = subprocess.run(["g++", "-std=c++17", "-O0", "-I", str(ROOT / "Veldanava" / "native" / "include"), "-o", str(binp), str(src)], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("không biên dịch được harness Asm:\n" + r.stderr[:2000])
    subprocess.run([str(binp)], check=True)
    ref = out.read_bytes()
    got = build_vel(tmp, "asm", [HERE / "cg_layout.veldanava", TC_TEXT, tc_chr_only_file(tmp),
                                  HERE / "elf_writer.veldanava", HERE / "cg_asm.veldanava"], HERE / "test_asm_main.veldanava", veldanc)
    return report("asm", ref, got)


def check_rt(tmp: Path, veldanc: str) -> bool:
    ref = build_cpp_ref(tmp, "rt", cpp_runtime(), CPP_RT_MAIN)
    got = build_vel(tmp, "rt", [HERE / "cg_layout.veldanava", TC_TEXT, tc_chr_only_file(tmp),
                                 HERE / "elf_writer.veldanava", HERE / "cg_asm.veldanava", HERE / "cg_rt.veldanava"],
                    HERE / "test_rt_main.veldanava", veldanc)
    return report("rt", ref, got)


def tc_chr_only_file(tmp: Path) -> Path:
    return _write(tmp / "tc_chr_only.veldanava", tc_chr_only())


def _write(p: Path, text: str) -> Path:
    p.write_text(text, encoding="utf-8")
    return p


def report(name: str, ref: bytes, got: bytes) -> bool:
    if ref == got:
        print(f"[{name}] khớp từng byte ({len(ref)} byte)")
        return True
    print(f"[{name}] LỆCH: {first_diff(ref, got)}")
    return False


def main() -> None:
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        sys.exit("cần đặt VELDANC=/đường/veldanc")
    wanted = sys.argv[1:] or ["asm", "rt"]
    ok = True
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        if "asm" in wanted:
            ok &= check_asm(tmp, veldanc)
        if "rt" in wanted:
            ok &= check_rt(tmp, veldanc)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
