#!/usr/bin/env python3
"""Kiểm thử Veldora: chạy binary Veldora trên từng file và so sánh đầu ra.

Kỳ vọng được ghi tay (không lấy từ đầu ra của chương trình). Dòng bắt đầu
bằng "[Veldora Hybrid]" hoặc "[OK]" là thông tin của runtime, bị bỏ qua.

Biến môi trường:
  VELDORA  đường dẫn tới binary Veldora (mặc định: build/Veldora/Veldora)
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VELDORA = os.environ.get("VELDORA", os.path.join(ROOT, "build", "Veldora", "Veldora"))

CASES = [
    (
        os.path.join(ROOT, "tests", "veldora", "ops.veldora"),
        [
            "small",
            "0", "1", "0", "1", "0",   # and, or, or-literal, not b, not a
            "-3",                       # subtract a
            "1", "0", "0",              # <=, >=, not_equals
            "3",                        # 7 divide 2
            "15",                       # (a add 2) multiply 3
            "1", "1", "0",              # precedence: and/or
        ],
    ),
    (
        os.path.join(ROOT, "tests", "veldora", "functions.veldora"),
        ["20", "120", "12", "7", "6", "99"],
    ),
    (
        os.path.join(ROOT, "tests", "test_veldora_lang.veldora"),
        [
            "Hello from Veldora!",
            "10", "20", "Veldora",
            "x < y",
            "10", "9", "8", "7", "6", "5", "4", "3", "2", "1",
            "10",
        ],
    ),
]


ERROR_CASES = [
    # (file, chuỗi phải có trong stderr, binary phải thoát khác 0)
    (
        os.path.join(ROOT, "tests", "veldora", "bad_arity.veldora"),
        "expects 2 argument(s), got 1",
    ),
]


def run_error_case(path, needle):
    with tempfile.TemporaryDirectory() as tmp:
        proc = subprocess.run(
            [VELDORA, path], cwd=tmp, capture_output=True, text=True, timeout=60
        )
    name = os.path.basename(path)
    if proc.returncode == 0:
        print(f"FAIL {name}: expected a non-zero exit code")
        return False
    if needle not in proc.stderr + proc.stdout:
        print(f"FAIL {name}: expected '{needle}' in output\n{proc.stderr}")
        return False
    print(f"PASS {name} (rejected: {needle})")
    return True


def run_case(path, expected):
    # Chạy trong thư mục tạm: Veldora ghi veldora.cache vào thư mục hiện tại.
    with tempfile.TemporaryDirectory() as tmp:
        proc = subprocess.run(
            [VELDORA, path], cwd=tmp, capture_output=True, text=True, timeout=60
        )
    lines = [
        ln for ln in proc.stdout.splitlines()
        if ln and not ln.startswith("[Veldora Hybrid]") and not ln.startswith("[OK]")
    ]
    name = os.path.basename(path)
    if proc.returncode != 0:
        print(f"FAIL {name}: exit {proc.returncode}\n{proc.stderr}")
        return False
    if lines != expected:
        print(f"FAIL {name}:\n  expected {expected}\n  got      {lines}")
        return False
    print(f"PASS {name} ({len(lines)} lines)")
    return True


def main():
    if not os.path.exists(VELDORA):
        print(f"Veldora binary not found: {VELDORA}")
        return 2
    results = [run_case(p, e) for p, e in CASES]
    results += [run_error_case(p, n) for p, n in ERROR_CASES]
    print(f"SUMMARY {sum(results)}/{len(results)} passed")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
