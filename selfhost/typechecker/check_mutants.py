#!/usr/bin/env python3
"""Đối chiếu sâu parser/typechecker/ownership của G2 với veldanc (C++) bằng đột biến văn bản.

Lấy mỗi tệp trong tests/ (positive, negative, native, ownership, native_errors) và sinh vài bản
đột biến có seed cố định (đổi kiểu, đổi phạm vi truy cập, xóa dòng, bỏ dấu ';', đổi tên định danh,
xóa mục Sanction, đổi số đối số). Với mỗi bản, so mã thoát và toàn bộ dòng chẩn đoán (tiền tố của
C++ main.cpp) giữa veldanc và G2. Bản lệch được lưu vào thư mục MUT_OUT để xem lại.

Cách dùng (từ gốc repo):
  VELDANC=$PWD/build/veldanc GEN=/đường/g2.elf python3 selfhost/typechecker/check_mutants.py
Biến tùy chọn: PER_FILE (mặc định 4), SEED (mặc định 20261225), MUT_OUT (mặc định /tmp/vbx/mut).
Thoát 0 nếu không có lệch.
"""
import os
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "selfhost" / "native"))
from check_diag import diag_lines  # noqa: E402  (cùng bộ tiền tố với check_diag)

DIRS = ["tests/positive", "tests/negative", "tests/native", "tests/ownership", "tests/native_errors"]
TYPES = ["origin_integer32", "origin_integer64", "judgment", "inscription", "origin_unsigned32"]
VIS = ["Genesis_Imperium", "Celestial_Innheritance", "Omniversal_Providence"]
WORD = re.compile(r"\b[a-z_][a-z_0-9]{2,}\b")
KEYWORDS = {"invoke", "establish", "verdict", "endure", "deliverance", "revelation", "unification",
            "separation", "absolute_severance", "cycle_shift", "genus", "composaggregate", "realm",
            "Incorporate", "Sanction", "Genesis", "bond", "nihility", "array", "traverse", "otherwise",
            "nextlaw", "fate", "immutable", "invoke", "proclaim", "extern", "keep", "vessel_of_creation"}


def occurrences(text, pattern):
    return [m for m in re.finditer(pattern, text)]


def mutate(text, rng):
    """Trả về (mô tả, văn bản đột biến) hoặc None nếu không áp dụng được."""
    ops = ["type", "vis", "delline", "semi", "ident", "sanction", "args"]
    op = rng.choice(ops)
    if op == "type":
        ms = occurrences(text, r"\b(origin_integer32|judgment|inscription|origin_unsigned32)\b")
        if not ms:
            return None
        m = rng.choice(ms)
        new = rng.choice([t for t in TYPES if t != m.group(0)])
        return (f"type {m.group(0)}->{new}", text[:m.start()] + new + text[m.end():])
    if op == "vis":
        ms = occurrences(text, r"\b(Genesis_Imperium|Celestial_Innheritance|Omniversal_Providence)\b")
        if not ms:
            return None
        m = rng.choice(ms)
        new = rng.choice([v for v in VIS if v != m.group(0)])
        return (f"vis {m.group(0)}->{new}", text[:m.start()] + new + text[m.end():])
    if op == "delline":
        lines = text.split("\n")
        idx = [i for i, L in enumerate(lines) if L.startswith("    ") and L.strip()]
        if not idx:
            return None
        i = rng.choice(idx)
        return (f"delline {i + 1}", "\n".join(lines[:i] + lines[i + 1:]))
    if op == "semi":
        ms = occurrences(text, r";\n")
        if not ms:
            return None
        m = rng.choice(ms)
        return ("semi-drop", text[:m.start()] + text[m.end() - 1:])  # bỏ ';' cuối dòng
    if op == "ident":
        ms = [m for m in occurrences(text, WORD.pattern) if m.group(0) not in KEYWORDS]
        if not ms:
            return None
        m = rng.choice(ms)
        return (f"ident {m.group(0)}", text[:m.start()] + "zq_missing" + text[m.end():])
    if op == "sanction":
        lines = text.split("\n")
        in_s = False
        idx = []
        for i, L in enumerate(lines):
            if L.startswith("Sanction:"):
                in_s = True
                continue
            if in_s and L.strip() == ";":
                in_s = False
                continue
            if in_s and L.strip().endswith(";"):
                idx.append(i)
        if not idx:
            return None
        i = rng.choice(idx)
        return (f"sanction-del {lines[i].strip()}", "\n".join(lines[:i] + lines[i + 1:]))
    if op == "args":
        ms = occurrences(text, r"\((\w+), ")
        if not ms:
            return None
        m = rng.choice(ms)
        return ("args drop-first", text[:m.start() + 1] + text[m.end():])
    return None


def run(cmd, cwd):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=600)


def main() -> int:
    veldanc = os.environ.get("VELDANC")
    gen = os.environ.get("GEN")
    if not veldanc or not gen:
        sys.exit("cần đặt VELDANC và GEN")
    per_file = int(os.environ.get("PER_FILE", "4"))
    seed = int(os.environ.get("SEED", "20261225"))
    mut_out = Path(os.environ.get("MUT_OUT", "/tmp/vbx/mut"))
    mut_out.mkdir(parents=True, exist_ok=True)
    files = []
    for d in DIRS:
        files += sorted((ROOT / d).glob("*.veldanava"))
    total = same = 0
    bad = []
    with tempfile.TemporaryDirectory() as td:
        tdp = Path(td)
        for f in files:
            src = f.read_text(encoding="utf-8")
            rng = random.Random(f"{seed}:{f.name}")
            seen = set()
            for k in range(per_file):
                r = mutate(src, rng)
                if r is None:
                    continue
                desc, text = r
                if text in seen or text == src:
                    continue
                seen.add(text)
                total += 1
                mp = tdp / f"m_{f.stem}_{k}.veldanava"
                mp.write_text(text, encoding="utf-8")
                out_c = tdp / "c.elf"
                out_v = tdp / "v.elf"
                for p in (out_c, out_v):
                    if p.exists():
                        p.unlink()
                r1 = run([veldanc, str(mp), "--native", "-o", str(out_c)], str(ROOT))
                r2 = run([gen, str(mp), str(out_v)], str(ROOT))
                lc = [l.replace(str(out_c), "<OUT>") for l in diag_lines(r1.stdout + r1.stderr)]
                lv = [l.replace(str(out_v), "<OUT>") for l in diag_lines(r2.stdout + r2.stderr)]
                ok = (r1.returncode == r2.returncode) and lc == lv
                if ok:
                    same += 1
                else:
                    name = f"{f.parent.name}_{f.stem}_{k}"
                    (mut_out / f"{name}.veldanava").write_text(text, encoding="utf-8")
                    bad.append((name, desc, r1.returncode, r2.returncode, lc[:3], lv[:3]))
    print(f"tổng đột biến: {total}; khớp: {same}; lệch: {len(bad)}")
    for name, desc, rc1, rc2, lc, lv in bad[:80]:
        print(f"[LỆCH] {name} ({desc}) rc C++={rc1} G2={rc2}")
        print(f"   C++: {lc}")
        print(f"   G2 : {lv}")
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
