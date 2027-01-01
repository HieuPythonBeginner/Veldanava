#!/usr/bin/env python3
"""Ghép bộ sinh mã native tự chủ thành một chương trình Veldanava (giai đoạn 5; chạy trọn bằng bootstrap.sh).

Cách dùng (từ gốc repo, cần biến VELDANC trỏ tới veldanc đã biên dịch):
  python3 selfhost/native/build_gen.py <tệp ra .veldanava>

Ghép: cg_layout, parser (trừ main), ownership thường và heap (trừ main), tc_text, các tệp typechecker
(trừ main), cg_asm, elf_writer, cg_rt, cg_core, cg_float, cg_win, cg_rt_win, cg_main. Tự sinh khối Sanction (thêm Sanc_invoke cho mọi hàm, và lặp theo thông báo
"is not sanctioned" của veldanc). Kết quả nằm ở <tệp ra>.bin khi biên dịch thành công.
"""
import os, re, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
SELF = os.path.dirname(HERE)
VELDANC = os.environ.get("VELDANC", "veldanc")
PARTS = [
    "native/cg_layout.veldanava",
    "parser/parser.veldanava",
    "ownership/normal_ownership.veldanava",
    "ownership/heap_ownership.veldanava",
    "typechecker/tc_text.veldanava",
    "typechecker/tc_types.veldanava",
    "typechecker/tc_tables.veldanava",
    "typechecker/tc_infer.veldanava",
    "typechecker/tc_check.veldanava",
    "typechecker/tc_gen.veldanava",
    "native/elf_writer.veldanava",
    "native/pe_writer.veldanava",
    "native/cg_asm.veldanava",
    "native/cg_rt.veldanava",
    "native/cg_core.veldanava",
    "native/cg_float.veldanava",
    "native/cg_win.veldanava",
    "native/cg_rt_win.veldanava",
]
MAIN_FILE = os.environ.get("CG_MAIN", "native/cg_main.veldanava")  # giữ nguyên hàm main của trình biên dịch
EXTRA_SANC = ["revelation();", "revelation<->inscribe_heap();", "revelation<->read_archive();",
              "revelation<->inscribe_archive();", "genesis_memory();", "akashic_write();", "akashic_read();",
              "bare_genesis();", "primordial_release();", "chain<->rune_at();", "chain<->cardinality();",
              "chain<->rune_fusion();", "chain<->seek_rune();", "chain<->fragment();", "invocation_arguments();", "invocation_count();",
              "Genesis_Imperium;", "Celestial_Innheritance;", "Omniversal_Providence;", "Existential_Archetype;",  # cấp phép phạm vi cho bộ sinh mã ghép
              "unification;", "separation;", "amplification;", "fragmentation;", "modulusesidue;",
              "metatron_and;", "uriel_or;", "sariel_xor;", "celestial_shift;", "inverse_shift;"]

def strip_main(text):
    # Bỏ hàm main của tệp (chỉ dùng khi ghép bộ sinh mã; tệp gốc giữ nguyên).
    return re.sub(r"^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke main\(\).*?^;\n", "", text, flags=re.M | re.S)

def main():
    out = sys.argv[1]
    srcs = []
    for p in PARTS:
        text = open(os.path.join(SELF, p), encoding="utf-8").read()
        srcs.append(strip_main(text))
    srcs.append(open((MAIN_FILE if os.path.isabs(MAIN_FILE) else os.path.join(SELF, MAIN_FILE)), encoding="utf-8").read())
    body = "\n".join(srcs)
    names = re.findall(r"^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke (\w+)\(", body, re.M)
    sanc = list(EXTRA_SANC) + [f"Sanc_invoke {n}();" for n in names if n != "main"]
    for _ in range(300):
        head = ("#Pre_Descent Primordial_Regalia\n#Beginning_Eden\nIncorporate revelation;\nIncorporate chain;\n\n"
                "Sanction:\n" + "".join("    " + s + "\n" for s in sanc) + ";\n\n")
        open(out, "w", encoding="utf-8").write(head + body)
        r = subprocess.run([VELDANC, out, "--native", "-o", out + ".bin"], capture_output=True, text=True, timeout=900)
        if r.returncode == 0:
            print("biên dịch OK:", out + ".bin")
            return 0
        m = re.search(r"function '([^']+)' is not sanctioned", r.stdout + r.stderr)
        mk = re.search(r"loại biến '(\w+)' chưa được cấp phép", r.stdout + r.stderr)
        if mk and not m:
            sanc.append(f"{mk.group(1)};")  # loại biến (establish/immutable/vessel_of_creation) của bộ sinh mã
            continue
        if not m:
            sys.stdout.write(r.stdout[-4000:]); sys.stderr.write(r.stderr[-2000:])
            return r.returncode or 4
        sanc.append(f"Sanc_invoke {m.group(1)}();")
    print("vượt quá số vòng sanction", file=sys.stderr)
    return 3

if __name__ == "__main__":
    sys.exit(main())
