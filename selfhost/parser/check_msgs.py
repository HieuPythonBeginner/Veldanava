#!/usr/bin/env python3
"""Đối chiếu THÔNG BÁO lỗi của parser Veldanava (native) với parser C++ trên các tệp .veldanava.

Chỉ xét tệp mà C++ báo lỗi cú pháp ("[PARSE ERROR] ...") hoặc lỗi Sanction ("[SANCTION ERROR] ...").
Thông báo của bên Veldanava là dòng đầu tiên bắt đầu bằng cùng tiền tố, in ra stdout.
Khác với check.py (chỉ so mã thoát), đây so nguyên văn thông báo.

Cách dùng (từ gốc repo):  VELDANC=/đường/veldanc python3 selfhost/parser/check_msgs.py [tệp...]
Không có tham số: quét tests/*/ (positive, negative, native, native_errors, ownership, showcase, modules).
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
PREFIXES = ("[PARSE ERROR] ", "[SANCTION ERROR] ")


def first_msg(text: str):
    for line in text.splitlines():
        for p in PREFIXES:
            if line.startswith(p):
                return line
    return None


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
        files = []
        for d in ("positive", "negative", "native", "native_errors", "ownership", "showcase", "modules"):
            files += sorted((ROOT / "tests" / d).glob("*.veldanava")) if (ROOT / "tests" / d).is_dir() else []
        files += sorted(ROOT.glob("showcase*.veldanava")) + sorted((ROOT / "modules").glob("*.veldanava"))
    total = checked = bad = 0
    with tempfile.TemporaryDirectory() as td:
        ast = Path(td) / "ast"
        tmp = Path(td)
        full = tmp / "parser_full.veldanava"   # parser + tc_chr (xem tc_chr_part.py)
        full.write_text((HERE / "parser.veldanava").read_text(encoding="utf-8") + "\n" + tc_chr_text(), encoding="utf-8")
        r = subprocess.run([veldanc, str(full), "--native", "-o", str(ast)],
                           capture_output=True, text=True, timeout=900)
        if r.returncode != 0 or not ast.exists():
            sys.exit("không biên dịch được parser Veldanava:\n" + r.stdout + r.stderr)
        for f in files:
            total += 1
            c = subprocess.run([veldanc, str(f)], capture_output=True, text=True, timeout=120)
            cmsg = first_msg(c.stderr + c.stdout)
            if cmsg is None:
                continue  # C++ không báo lỗi parse/sanction: không thuộc phạm vi so sánh này
            checked += 1
            v = subprocess.run([str(ast), str(f)], capture_output=True, text=True, timeout=120)
            vmsg = first_msg(v.stdout)
            if vmsg != cmsg:
                bad += 1
                rel = f.relative_to(ROOT) if f.is_relative_to(ROOT) else f
                print(f"KHÁC: {rel}")
                print(f"   C++        : {cmsg}")
                print(f"   Veldanava  : {vmsg}")
    print(f"tổng {total}, có lỗi C++ {checked}, khác thông báo {bad}, khớp {checked - bad}")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
