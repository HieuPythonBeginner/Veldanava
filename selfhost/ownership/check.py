#!/usr/bin/env python3
"""Đối chiếu kiểm tra heap ownership Veldanava (selfhost) với C++ (check_heap).

Cách làm:
  1. Ghép selfhost/parser/parser.veldanava (bỏ hàm main của parser) với
     heap_ownership.veldanava (checker + main mới). Các dòng `//@sanction ...` của checker
     được chèn vào khối Sanction của parser.
  2. Biên dịch tổ hợp đó bằng veldanc (native).
  3. Với mỗi tệp .veldanava: so thông báo "[OWNERSHIP ERROR] ..." của C++ (stderr, qua
     veldanc gốc) với thông báo của bản Veldanava (stdout). Lỗi heap (tiếng Việt) phải trùng
     từng dòng; không có lỗi thì bản Veldanava cũng không báo lỗi; lỗi ownership thường của
     C++ (tiếng Anh) thì bỏ qua vì C++ dừng trước khi tới heap.

Cách dùng (từ gốc repo):  VELDANC=/đường/veldanc python3 selfhost/ownership/check.py [tệp...]
Mặc định quét tests/ownership/, tests/positive/, tests/negative/ và selfhost/ownership/cases/.
Chỉ chạy trên x86-64 Linux (parser Veldanava biên dịch native).
"""
import os
import platform
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
HERE = Path(__file__).resolve().parent
PARSER = ROOT / "selfhost" / "parser" / "parser.veldanava"
FRAG = HERE / "heap_ownership.veldanava"
MAIN_MARK = "// ---------- main ----------"
SAN_END = "\n;\n\nGenesis:"
OWN_TAG = "[OWNERSHIP ERROR]"


def combine() -> str:
    parser = PARSER.read_text(encoding="utf-8")
    cut = parser.index(MAIN_MARK)
    head, frag = parser[:cut], FRAG.read_text(encoding="utf-8")
    extra = []
    for line in frag.splitlines():
        if line.startswith("//@sanction ") and line.strip() != "//@sanction-begin":
            extra.append("    " + line[len("//@sanction "):].strip())
    marker = head.index(SAN_END)
    head = head[:marker] + "\n" + "\n".join(extra) + head[marker:]
    return head + "\n" + frag


def build(tmp: Path, veldanc: str) -> Path:
    src = tmp / "heap_check.veldanava"
    src.write_text(combine(), encoding="utf-8")
    exe = tmp / "heap_check"
    r = subprocess.run([veldanc, str(src), "--native", "-o", str(exe)],
                       capture_output=True, text=True, timeout=900)
    if r.returncode != 0 or not exe.exists():
        sys.exit("không biên dịch được checker Veldanava:\n" + r.stdout + r.stderr)
    return exe


def cpp_result(veldanc: str, path: Path):
    r = subprocess.run([veldanc, str(path)], capture_output=True, text=True, timeout=120)
    for line in r.stderr.splitlines():
        if line.startswith(OWN_TAG):
            return line
    return None


def vel_result(exe: Path, path: Path):
    r = subprocess.run([str(exe), str(path)], capture_output=True, text=True, timeout=120)
    for line in r.stdout.splitlines():
        if line.startswith(OWN_TAG):
            return line
    return None


def main():
    if platform.system() != "Linux" or platform.machine() not in ("x86_64", "AMD64"):
        print("bỏ qua: checker Veldanava chỉ biên dịch native trên x86-64 Linux")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        sys.exit("cần đặt VELDANC=/đường/veldanc")
    if len(sys.argv) > 1:
        files = [Path(a).resolve() for a in sys.argv[1:]]
    else:
        files = (sorted((ROOT / "tests" / "ownership").glob("*.veldanava"))
                 + sorted((ROOT / "tests" / "positive").glob("*.veldanava"))
                 + sorted((ROOT / "tests" / "negative").glob("*.veldanava"))
                 + sorted((HERE / "cases").glob("*.veldanava")))
    total = bad = skipped = 0
    with tempfile.TemporaryDirectory() as td:
        exe = build(Path(td), veldanc)
        for f in files:
            total += 1
            c = cpp_result(veldanc, f)
            v = vel_result(exe, f)
            rel = f.relative_to(ROOT) if f.is_relative_to(ROOT) else f
            # C++ chạy pass ownership thường trước check_heap: nếu pass thường đã báo lỗi
            # (thông báo tiếng Anh, ASCII) thì không có kết quả heap để so sánh.
            if c is not None and c.isascii():
                skipped += 1
                continue
            # Lỗi heap (tiếng Việt) phải trùng từng dòng; không có lỗi thì bản Veldanava
            # cũng không được báo lỗi.
            if c != v:
                bad += 1
                print(f"KHÁC: {rel}\n  C++:       {c}\n  Veldanava: {v}")
    print(f"tổng {total}, bỏ qua (lỗi ownership thường trước) {skipped}, "
          f"khác {bad}, khớp {total - skipped - bad}")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
