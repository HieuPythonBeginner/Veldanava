#!/usr/bin/env python3
"""Kiểm thử quyền sở hữu con trỏ heap (move, free, rò rỉ, nhánh, vòng lặp).

- tests/ownership/*.veldanava: phải bị từ chối khi biên dịch, stderr chứa "[OWNERSHIP ERROR]"
  và chuỗi trong *.expected.

Trình biên dịch lấy từ biến môi trường VELDANC (giống test_runner.py).
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OWN_DIR = ROOT / "tests" / "ownership"


def main() -> int:
    veldanc = os.environ.get("VELDANC")
    if not veldanc or not Path(veldanc).exists():
        print("ERROR: đặt VELDANC trỏ tới veldanc")
        return 2

    passed = failed = 0
    for src in sorted(OWN_DIR.glob("*.veldanava")):
        needle = src.with_suffix(".expected").read_text(encoding="utf-8").strip()
        r = subprocess.run([veldanc, str(src)], capture_output=True, text=True, timeout=30)
        ok = r.returncode != 0 and "[OWNERSHIP ERROR]" in r.stderr and needle in r.stderr
        if ok:
            print(f"PASS {src.name}")
            passed += 1
        else:
            print(f"FAIL {src.name}: rc={r.returncode} không thấy '{needle}'\n{r.stdout}{r.stderr}")
            failed += 1

    print(f"SUMMARY ownership pass={passed} fail={failed}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
