#!/usr/bin/env python3
"""Kiểm thử biên dịch native (x86-64 Linux, ELF sinh trực tiếp).

- tests/native/*.veldanava: biên dịch với --native, chạy, so stdout với *.expected (exit 0).
- tests/native_errors/*.veldanava: *.expected là chuỗi phải xuất hiện trong stderr.
  Nếu lỗi xảy ra lúc biên dịch thì phải có "[NATIVE ERROR]". Nếu lỗi xảy ra lúc chạy
  thì exit code phải là 1.

Trình biên dịch lấy từ biến môi trường VELDANC (giống test_runner.py).
"""
import os
import platform
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NATIVE_DIR = ROOT / "tests" / "native"
ERROR_DIR = ROOT / "tests" / "native_errors"
# FFI (extern/foreign, gọi libc qua ELF động): tách riêng vì bộ tự chủ chưa hỗ trợ FFI.
FFI_DIR = ROOT / "tests" / "native_ffi"
FFI_ERROR_DIR = ROOT / "tests" / "native_ffi_errors"


def native_supported() -> bool:
    return sys.platform.startswith("linux") and platform.machine() in ("x86_64", "AMD64")


def compile_native(veldanc: str, src: Path, out: Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        [veldanc, str(src), "--native", "-o", str(out)],
        capture_output=True, text=True, timeout=60,
    )


def run_binary(exe: Path, stdin_text: str = "", env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run([str(exe)], input=stdin_text, capture_output=True, text=True, timeout=30, env=env)


def ffi_helper_env(src: Path, tmpdir: Path) -> dict | None:
    """FFI có thư viện C phụ (<tên>.c cạnh tệp .veldanava): biên dịch thành .so và nạp bằng LD_PRELOAD."""
    helper = src.with_suffix(".c")
    if not helper.exists():
        return None
    lib = tmpdir / (src.stem + "_helper.so")
    subprocess.run(["gcc", "-shared", "-fPIC", "-O0", "-o", str(lib), str(helper)], check=True, timeout=60)
    env = dict(os.environ)
    env["LD_PRELOAD"] = str(lib)
    return env


def main() -> int:
    if not native_supported():
        print("SKIP native tests: chỉ hỗ trợ Linux x86-64")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc or not Path(veldanc).exists():
        print("ERROR: đặt VELDANC trỏ tới veldanc")
        return 2

    passed = failed = 0
    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = Path(tmp)

        for src in sorted(NATIVE_DIR.glob("*.veldanava")) + sorted(FFI_DIR.glob("*.veldanava")):
            expected = src.with_suffix(".expected").read_text(encoding="utf-8")
            exe = tmpdir / src.stem
            c = compile_native(veldanc, src, exe)
            if c.returncode != 0:
                print(f"FAIL {src.name}: biên dịch lỗi\n{c.stderr}{c.stdout}")
                failed += 1
                continue
            stdin_path = src.with_suffix(".stdin")  # tùy chọn: nội dung stdin
            stdin_text = stdin_path.read_text(encoding="utf-8") if stdin_path.exists() else ""
            r = run_binary(exe, stdin_text, ffi_helper_env(src, tmpdir) if src.parent == FFI_DIR else None)
            if r.returncode != 0 or r.stdout != expected:
                print(f"FAIL {src.name}: rc={r.returncode}\n--- got\n{r.stdout}--- expected\n{expected}{r.stderr}")
                failed += 1
                continue
            print(f"PASS {src.name}")
            passed += 1

        for src in sorted(ERROR_DIR.glob("*.veldanava")) + sorted(FFI_ERROR_DIR.glob("*.veldanava")):
            needle = src.with_suffix(".expected").read_text(encoding="utf-8").strip()
            exe = tmpdir / src.stem
            c = compile_native(veldanc, src, exe)
            if c.returncode != 0:
                ok = "[NATIVE ERROR]" in c.stderr and needle in c.stderr
                detail = c.stderr
            else:
                r = run_binary(exe)
                ok = r.returncode == 1 and needle in r.stderr
                detail = f"rc={r.returncode} stderr={r.stderr}"
            if ok:
                print(f"PASS {src.name} (lỗi đúng như kỳ vọng)")
                passed += 1
            else:
                print(f"FAIL {src.name}: không thấy '{needle}'\n{detail}")
                failed += 1

    print(f"SUMMARY native pass={passed} fail={failed}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
