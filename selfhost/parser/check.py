#!/usr/bin/env python3
"""Đối chiếu parser Veldanava (native) với parser C++ trên các tệp .veldanava.

So sánh cây AST theo định dạng chung (xem dump_ast.cpp). Hai bên cùng báo lỗi (mã thoát 2 =
cú pháp, 1 = Sanction) và trùng mã thì coi là khớp.

Cách dùng (từ gốc repo):  VELDANC=/đường/veldanc python3 selfhost/parser/check.py [tệp...]
Không có tham số: quét tests/positive/ và tests/negative/ (kiểm tra cả trường hợp lỗi).
Chỉ chạy trên x86-64 Linux (parser Veldanava biên dịch native).
"""
import os
import platform
import subprocess
import sys
import tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from tc_chr_part import tc_chr_text  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent.parent
HERE = Path(__file__).resolve().parent
COMPILER = ROOT / "Veldanava" / "compiler" / "src"
FRONT = COMPILER / "frontend"


def build(tmp: Path, veldanc: str):
    dump = tmp / "dump_ast"
    r = subprocess.run(
        ["g++", "-std=c++17", "-O1", f"-I{COMPILER}", f"-I{FRONT}",
         str(HERE / "dump_ast.cpp"),
         str(FRONT / "parser" / "parser.cpp"),
         str(FRONT / "lexer" / "lexer.cpp"),
         "-o", str(dump)],
        capture_output=True, text=True, timeout=600)
    if r.returncode != 0:
        sys.exit("không biên dịch được trình in AST C++:\n" + r.stderr)
    ast = tmp / "ast"
    full = tmp / "parser_full.veldanava"   # parser + tc_chr (parser dùng tc_chr khi in lỗi ra stderr)
    full.write_text((HERE / "parser.veldanava").read_text(encoding="utf-8") + "\n" + tc_chr_text(), encoding="utf-8")
    r = subprocess.run([veldanc, str(full), "--native", "-o", str(ast)],
                       capture_output=True, text=True, timeout=600)
    if r.returncode != 0 or not ast.exists():
        sys.exit("không biên dịch được parser Veldanava:\n" + r.stdout + r.stderr)
    return dump, ast


def run(binary, path: Path):
    r = subprocess.run([str(binary), str(path)], capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout


def main():
    if platform.system() != "Linux" or platform.machine() not in ("x86_64", "AMD64"):
        print("bỏ qua: parser Veldanava chỉ biên dịch native trên x86-64 Linux")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        sys.exit("cần đặt VELDANC=/đường/veldanc")
    if len(sys.argv) > 1:
        files = [Path(a).resolve() for a in sys.argv[1:]]
    else:
        files = sorted((ROOT / "tests" / "positive").glob("*.veldanava")) + \
                sorted((ROOT / "tests" / "negative").glob("*.veldanava"))
    total = fail = 0
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        dump, ast = build(tmp, veldanc)
        for f in files:
            total += 1
            crc, cout = run(dump, f)
            vrc, vout = run(ast, f)
            # Mã 2 = lỗi cú pháp, mã 1 = lỗi Sanction. Khi cả hai cùng lỗi thì mã phải trùng.
            c_err = crc in (1, 2)
            v_err = vrc in (1, 2)
            if c_err or v_err:
                ok = c_err and v_err and crc == vrc
            else:
                ok = crc == 0 and vrc == 0 and cout == vout
            if not ok:
                fail += 1
                rel = f.relative_to(ROOT) if f.is_relative_to(ROOT) else f
                print(f"KHÁC: {rel} (C++ rc={crc}, Veldanava rc={vrc})")
                if not (c_err or v_err):
                    cl = cout.splitlines()
                    vl = vout.splitlines()
                    for i, (a, b) in enumerate(zip(cl, vl)):
                        if a != b:
                            print(f"   dòng {i + 1}: C++ '{a}' / Veldanava '{b}'")
                            break
                    else:
                        print(f"   độ dài: C++ {len(cl)} dòng, Veldanava {len(vl)} dòng")
    print(f"tổng {total}, khác {fail}, khớp {total - fail}")
    return 0 if fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
