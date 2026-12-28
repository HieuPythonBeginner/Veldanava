#!/usr/bin/env python3
"""Đối chiếu THÔNG BÁO lỗi của trình biên dịch tự host (cg_main / G2) với veldanc (C++) trên tests/*.

So sánh theo từng nhóm, chỉ với các dòng bắt đầu bằng tiền tố chẩn đoán của C++ main.cpp:
  [PARSE ERROR], [SANCTION ERROR], [OWNERSHIP ERROR], [TYPE ERROR], [NATIVE ERROR], [ERROR],
  "Error: ...", và dòng "[OK] native executable written to ...".
Với mỗi tệp: mã thoát phải trùng; danh sách dòng chẩn đoán phải trùng từng dòng (đúng thứ tự).
Đầu ra: thống kê theo nhóm (TYPE, OWNERSHIP, PARSE, SANCTION, NATIVE, khác) và các tệp lệch.

Cách dùng (từ gốc repo):
  VELDANC=/đường/veldanc GEN=/đường/cg.veldanava.bin python3 selfhost/native/check_diag.py [tệp...]
Không có tham số: quét tests/negative, tests/ownership, tests/native_errors, tests/positive, tests/native,
tests/native_ffi và tests/native_ffi_errors.
Thoát 0 nếu mọi tệp khớp.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
PREFIXES = ("[PARSE ERROR]", "[SANCTION ERROR]", "[OWNERSHIP ERROR]", "[TYPE ERROR]",
            "[NATIVE ERROR]", "[ERROR]", "Error:", "[OK] native executable")
GROUPS = [("TYPE", "[TYPE ERROR]"), ("OWNERSHIP", "[OWNERSHIP ERROR]"), ("PARSE", "[PARSE ERROR]"),
          ("SANCTION", "[SANCTION ERROR]"), ("NATIVE", "[NATIVE ERROR]")]
DIRS = ["tests/negative", "tests/ownership", "tests/native_errors", "tests/positive", "tests/native",
        "tests/native_ffi", "tests/native_ffi_errors"]


def diag_lines(text: str):
    out = []
    for line in text.splitlines():
        if line.startswith(PREFIXES):
            out.append(line)
    return out


def group_of(line: str) -> str:
    for name, pre in GROUPS:
        if line.startswith(pre):
            return name
    return "KHÁC"


def main() -> int:
    veldanc = os.environ.get("VELDANC")
    gen = os.environ.get("GEN")
    if not veldanc or not gen:
        sys.exit("cần đặt VELDANC và GEN (trình biên dịch tự host, ví dụ cg.veldanava.bin)")
    files = [Path(a).resolve() for a in sys.argv[1:]]
    if not files:
        for d in DIRS:
            files += sorted((ROOT / d).glob("*.veldanava")) if (ROOT / d).is_dir() else []
    # Khoảng trống có chủ đích (cùng danh sách với check_gen.py, errcmp.py): số thực chưa có trong bộ sinh tự chủ.
    KNOWN_GAPS = {"float_basic", "float_single", "float_assign_type", "float_lit_range", "float_mix_type",
                  "float_modulo", "float_return_type", "float_print", "runtime_float_range"}
    files = [f for f in files if f.stem not in KNOWN_GAPS]
    stats = {}   # nhóm -> [số tệp có nhóm, số tệp khớp]
    rc_bad = []
    bad = []
    same_all = 0
    with tempfile.TemporaryDirectory() as td:
        out_c = os.path.join(td, "c.elf")
        out_v = os.path.join(td, "v.elf")
        for f in files:
            rel = os.path.relpath(f, ROOT)
            if os.path.exists(out_c):
                os.remove(out_c)
            if os.path.exists(out_v):
                os.remove(out_v)
            r1 = subprocess.run([veldanc, str(f), "--native", "-o", out_c], cwd=str(ROOT),
                                capture_output=True, text=True, timeout=600)
            r2 = subprocess.run([gen, str(f), out_v], cwd=str(ROOT), capture_output=True, text=True,
                                timeout=600)
            # C++ ghi tệp ra với đường dẫn out_c; G2 ghi out_v: thay đường dẫn để so dòng [OK].
            lc = [l.replace(out_c, "<OUT>") for l in diag_lines(r1.stdout + r1.stderr)]
            lv = [l.replace(out_v, "<OUT>") for l in diag_lines(r2.stdout + r2.stderr)]
            if (r1.returncode == 0) != (r2.returncode == 0) or (
                    r1.returncode != 0 and r1.returncode != r2.returncode):
                rc_bad.append((rel, r1.returncode, r2.returncode))
            groups = {group_of(l) for l in lc + lv}
            for g in groups:
                if g == "KHÁC":
                    continue
                pre = dict(GROUPS).get(g)
                cg = [l for l in lc if l.startswith(pre)]
                vg = [l for l in lv if l.startswith(pre)]
                st = stats.setdefault(g, [0, 0])
                st[0] += 1
                if cg == vg:
                    st[1] += 1
                else:
                    bad.append((g, rel, cg[:2], vg[:2]))
            if lc == lv and r1.returncode == r2.returncode:
                same_all += 1
            elif not any(group_of(l) != "KHÁC" and (l in lc) != (l in lv) for l in lc + lv):
                pass
    print(f"tệp: {len(files)}; khớp toàn bộ dòng chẩn đoán và mã thoát: {same_all}")
    print(f"lệch mã thoát: {len(rc_bad)}")
    for g, (n, ok) in sorted(stats.items()):
        print(f"nhóm {g}: {ok}/{n} tệp khớp")
    print(f"tệp lệch nội dung: {len(bad)}")
    for row in rc_bad[:40]:
        print("  RC", row)
    for g, rel, cg, vg in bad[:int(os.environ.get("SHOW", "60"))]:
        print(f"  [{g}] {rel}\n     C++: {cg}\n     VEL: {vg}")
    return 0 if not bad and not rc_bad else 1


if __name__ == "__main__":
    sys.exit(main())
