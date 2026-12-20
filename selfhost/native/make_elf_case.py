#!/usr/bin/env python3
"""Sinh một ca kiểm thử cho bộ ghi ELF Veldanava (elf_writer.veldanava).

Cách dùng (từ gốc repo):
  python3 selfhost/native/make_elf_case.py <tệp ELF C++ mẫu> <tệp .veldanava đầu ra> <đường dẫn ghi ra>

bss được lấy từ chính tệp mẫu: p_memsz - p_filesz (chính là gen.bss_size() của bản C++).

Lấy phần mã (sau 120 byte header) của ELF C++ mẫu, đưa vào một mảng literal, rồi dựng lại ELF
bằng elf_build và ghi ra bằng revelation<->inscribe_heap. Kết quả phải giống hệt tệp mẫu.
"""
import sys
from pathlib import Path

HDR = 120  # 64 byte ELF header + 56 byte program header (khớp build_elf_x64)
HERE = Path(__file__).resolve().parent

HEADER = """#Pre_Descent Primordial_Regalia
#Beginning_Eden
Incorporate revelation;
Incorporate chain;

Sanction:
    Existential_Archetype;
    Omniversal_Providence;
    establish;
    revelation();
    revelation<->inscribe_heap();
    cardinality();
    genesis_memory();
    akashic_write();
    manifest();
    Sanc_invoke elf_put();
    Sanc_invoke elf_header();
    Sanc_invoke elf_build();
    unification;
    separation;
    amplification;
    fragmentation;
    modulusesidue;
;

"""


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    sample, out_src, out_bin = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
    raw = sample.read_bytes()
    filesz = int.from_bytes(raw[96:104], "little")
    memsz = int.from_bytes(raw[104:112], "little")
    bss = memsz - filesz
    code = sample.read_bytes()[HDR:]
    lit = ", ".join(str(b) for b in code)
    lib = (HERE / "elf_writer.veldanava").read_text(encoding="utf-8")
    lib = lib[lib.index("Genesis:"):]
    main_fn = f"""
genesis Omniversal_Providence invoke main() -> origin_integer32:
    genesis establish origin_integer32[] code = [{lit}];
    genesis establish heap h = genesis_memory(120 + cardinality(code));
    genesis elf_build(h, code, 4194304, {bss});
    genesis revelation(revelation<->inscribe_heap("{out_bin}", h));
    genesis manifest(h);
    genesis deliverance 0;
;
"""
    out_src.write_text(HEADER + lib + main_fn, encoding="utf-8")
    print(f"wrote {out_src} (code {len(code)} byte)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
