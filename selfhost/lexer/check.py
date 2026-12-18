#!/usr/bin/env python3
"""Đối chiếu lexer Veldanava (native) với lexer C++ trên mọi tệp .veldanava trong repo.

Cách dùng (từ gốc repo):  VELDANC=/đường/veldanc python3 selfhost/lexer/check.py [tệp...]
Không có tham số: quét tests/, modules/, selfhost/, Veldanava/ (toàn bộ .veldanava).
Chỉ chạy trên x86-64 Linux (lexer Veldanava biên dịch native).
"""
import os
import platform
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
HERE = Path(__file__).resolve().parent
LEXDIR = ROOT / "Veldanava" / "compiler" / "src" / "frontend" / "lexer"


def build(tmp: Path, veldanc: str):
    dump = tmp / "dump_tokens"
    r = subprocess.run(
        ["g++", "-std=c++17", "-O1", f"-I{LEXDIR}", str(HERE / "dump_tokens.cpp"),
         str(LEXDIR / "lexer.cpp"), "-o", str(dump)],
        capture_output=True, text=True, timeout=300)
    if r.returncode != 0:
        sys.exit("không biên dịch được trình in token C++:\n" + r.stderr)
    lex = tmp / "lex"
    r = subprocess.run([veldanc, str(HERE / "lexer.veldanava"), "--native", "-o", str(lex)],
                       capture_output=True, text=True, timeout=300)
    if r.returncode != 0:
        sys.exit("lexer Veldanava không biên dịch native được:\n" + r.stdout + r.stderr)
    return dump, lex


def files(args):
    if args:
        return [Path(a).resolve() for a in args]
    out = []
    for d in ("tests", "modules", "selfhost", "Veldanava"):
        out += sorted((ROOT / d).rglob("*.veldanava"))
    return out


def main() -> int:
    if not (sys.platform.startswith("linux") and platform.machine() in ("x86_64", "AMD64")):
        print("SKIP selfhost lexer: chỉ hỗ trợ Linux x86-64")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc or not Path(veldanc).exists():
        print("ERROR: đặt VELDANC trỏ tới veldanc")
        return 2
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        dump, lex = build(tmp, veldanc)
        ok = bad = 0
        for f in files(sys.argv[1:]):
            ref = subprocess.run([str(dump), str(f)], capture_output=True, text=True, timeout=60)
            got = subprocess.run([str(lex), str(f)], capture_output=True, text=True, timeout=60)
            if ref.returncode != 0 or got.returncode != 0:
                # Lỗi thụt lề: C++ ném ngoại lệ, lexer Veldanava trả mã 2. Chỉ so mã thoát.
                if ref.returncode == got.returncode:
                    ok += 1
                    continue
                bad += 1
                print(f"FAIL {f.relative_to(ROOT)}: mã thoát C++={ref.returncode} Veldanava={got.returncode}")
                continue
            if ref.stdout == got.stdout:
                ok += 1
            else:
                bad += 1
                a, b = ref.stdout.splitlines(), got.stdout.splitlines()
                i = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
                print(f"FAIL {f.relative_to(ROOT)}: khác tại dòng in thứ {i // 3 + 1} "
                      f"(C++ {a[i - i % 3:i - i % 3 + 3]}, Veldanava {b[i - i % 3:i - i % 3 + 3]})")
        print(f"SUMMARY lexer pass={ok} fail={bad}")
        return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
