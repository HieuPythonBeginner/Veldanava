#!/usr/bin/env python3
"""Kiểm thử ví dụ trong tài liệu: mọi khối ```veldanava trong README và docs/ phải biên dịch và chạy.

- Mỗi khối được ghi ra một tệp .veldanava tạm rồi chạy bằng veldanc (VM).
- Thành công khi stdout có "[OK] Executed" (mã thoát của chương trình không được kiểm).
- Khối cố ý báo lỗi phải được chú thích (không để là khối ```veldanava chạy được).

Trình biên dịch lấy từ biến môi trường VELDANC (giống test_runner.py).
Chạy từ gốc repo: VELDANC=$PWD/build/veldanc python3 tests/docs_examples_test.py
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS = ["README.md", "TEMP_RELEASE_INSTRUCTIONS.md", "TODO.md", "selfhost/README.md",
        "docs/KEYWORDS.md", "docs/LANGUAGE_RULES.md", "docs/QUICKSTART.md", "docs/annotations.md",
        "docs/design/licensing.md", "docs/design/platforms.md", "docs/design/veldora.md",
        "docs/design/velgrynd.md", "docs/design/velzard.md",
        ".kilo/plans/permission-system.md", ".kilo/plans/keywords-permission-system.md"]
BLOCK = re.compile(r"```veldanava[^\n]*\n(.*?)```", re.S)


def main() -> int:
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        print("ERROR: đặt VELDANC trỏ tới veldanc")
        return 2
    total = 0
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        for rel in DOCS:
            path = ROOT / rel
            if not path.exists():
                continue
            text = path.read_text(encoding="utf-8")
            for m in BLOCK.finditer(text):
                total += 1
                line = text[:m.start()].count("\n") + 1
                src = Path(tmp) / f"ex_{total}.veldanava"
                src.write_text(m.group(1), encoding="utf-8")
                r = subprocess.run([veldanc, str(src)], capture_output=True, text=True,
                                   stdin=subprocess.DEVNULL, timeout=30, cwd=str(ROOT))
                if "[OK] Executed" not in r.stdout:
                    first = next((x for x in (r.stderr + r.stdout).split("\n") if x.strip()), "")
                    failed.append(f"{rel}:{line}: {first[:160]}")
    for f in failed:
        print("FAIL", f)
    print(f"docs examples: total={total} fail={len(failed)}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
