#!/usr/bin/env python3
"""Kiểm thử windows-x64 CHẠY THẬT: biên dịch bằng `veldanc --native --target windows-x64`, rồi chạy
trực tiếp file .exe trên hệ điều hành Windows (không mô phỏng). Chạy trong CI trên runner windows-latest
(xem .github/workflows/windows-native.yml). Trên Linux script này không chạy được vì cần PE thật.

Cùng bộ ca với tests/windows_test.py (bản Unicorn):
- tests/native/*.veldanava có *.expected: stdout phải khớp từng byte, mã thoát 0; có *.stdin thì đưa vào stdin.
- tests/native_errors/runtime_*.veldanava: thông báo trong *.expected phải có trong stdout/stderr, mã thoát 1.
- tests/positive/test_io_stdlib.veldanava và test_argv_bytes.veldanava (có *.args, *.exitcode).
- read_line với đầu vào CRLF (console Windows) phải cho cùng kết quả với bản LF.

Biến môi trường VELDANC trỏ tới veldanc.exe đã biên dịch.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

# Console Windows mặc định cp1252: in tiếng Việt sẽ lỗi. Ép UTF-8.
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
sys.stderr.reconfigure(encoding="utf-8", errors="replace")

ROOT = Path(__file__).resolve().parent.parent
NATIVE_DIR = ROOT / "tests" / "native"
FFI_WIN_DIR = ROOT / "tests" / "native_ffi_windows"
FFI_WIN_ERR_DIR = ROOT / "tests" / "native_ffi_windows_errors"
ERROR_DIR = ROOT / "tests" / "native_errors"
FILE_TESTS = [ROOT / "tests" / "positive" / "test_io_stdlib.veldanava"]
ARGV_TESTS = [ROOT / "tests" / "positive" / "test_argv_bytes.veldanava"]
TIMEOUT = 60


class _Out:
    """Kết quả biên dịch (đầu ra dạng bytes, giải mã UTF-8 có thay thế để không lỗi trên console cp1252)."""
    def __init__(self, r):
        self.returncode = r.returncode
        self.stdout = r.stdout.decode("utf-8", "replace")
        self.stderr = r.stderr.decode("utf-8", "replace")


def read_lf(path):
    """Đọc tệp dạng bytes và đổi CRLF thành LF: runner Windows checkout với autocrlf nên tệp có \\r\\n."""
    return path.read_bytes().replace(b"\r\n", b"\n")


def compile_win(veldanc, src, out):
    r = subprocess.run([veldanc, str(src), "--native", "--target", "windows-x64", "-o", str(out)],
                       capture_output=True, timeout=180, cwd=ROOT)
    return _Out(r)


def run_exe(exe, stdin=b"", args=()):
    """Chạy PE thật. Trả (stdout, stderr, mã thoát). Hết giờ hoặc loader từ chối file thì mã thoát -1."""
    try:
        r = subprocess.run([str(exe), *args], input=stdin, capture_output=True, timeout=TIMEOUT)
        return r.stdout, r.stderr, r.returncode
    except subprocess.TimeoutExpired:
        return b"", b"timeout", -1
    except OSError as e:
        return b"", ("OSError: %s" % e).encode("utf-8", "replace"), -1


def main():
    veldanc = os.environ.get("VELDANC")
    print("windows_native: os=%s VELDANC=%s tồn tại=%s" % (os.name, veldanc, bool(veldanc and Path(veldanc).exists())))
    if not veldanc or not Path(veldanc).exists():
        print("Cần biến VELDANC trỏ tới veldanc.exe đã biên dịch.", file=sys.stderr)
        return 2
    if os.name != "nt":
        print("SKIP windows_native: script này chỉ chạy trên Windows (PE thật).")
        return 0

    failures = []
    passed = 0
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        os.chdir(tmp)  # tệp tạm của các ca ghi/đọc nằm trong thư mục tạm
        for src in sorted(NATIVE_DIR.glob("*.veldanava")):
            exp_path = src.with_suffix(".expected")
            if not exp_path.exists():
                continue
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            stdin_path = src.with_suffix(".stdin")
            stdin = read_lf(stdin_path) if stdin_path.exists() else b""
            out, err, code = run_exe(exe, stdin)
            if out != read_lf(exp_path):
                want = read_lf(exp_path)
                failures.append("%s: stdout khác *.expected (mã %s, dài %d so với %d; ra %r; cần %r; stderr %r)"
                                % (src.name, code, len(out), len(want), out[:90], want[:90], err[:120]))
            elif code != 0:
                failures.append("%s: mã thoát %s, cần 0" % (src.name, code))
            else:
                passed += 1

        # FFI Windows (DLL thật: kernel32/ucrtbase/ws2_32): stdout khớp, putchar xen revelation đúng thứ tự.
        for src in sorted(FFI_WIN_DIR.glob("*.veldanava")):
            exp_path = src.with_suffix(".expected")
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            out, err, code = run_exe(exe, b"")
            if out != read_lf(exp_path):
                failures.append("%s: stdout khác *.expected (mã %s; ra %r; stderr %r)" % (src.name, code, out[:90], err[:120]))
            elif code != 0:
                failures.append("%s: mã thoát %s, cần 0" % (src.name, code))
            else:
                passed += 1

        # Foreign ngoài bảng FFI Windows: biên dịch phải bị từ chối với thông báo rõ ràng.
        for src in sorted(FFI_WIN_ERR_DIR.glob("*.veldanava")):
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            msg = p.stdout + p.stderr
            if isinstance(msg, bytes):
                msg = msg.decode("utf-8", "replace")
            if p.returncode == 0 or "chưa có trong bảng FFI của Windows" not in msg:
                failures.append("%s: cần từ chối biên dịch với thông báo bảng FFI (rc=%s)" % (src.name, p.returncode))
            else:
                passed += 1

        for src in sorted(ERROR_DIR.glob("runtime_*.veldanava")):
            exp_path = src.with_suffix(".expected")
            if not exp_path.exists():
                continue
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được" % src.name)
                continue
            out, err, code = run_exe(exe)
            msg = exp_path.read_text(encoding="utf-8").strip()
            text = (out + err).decode("utf-8", "replace")
            if code != 1 or msg not in text:
                failures.append("%s: cần thông báo %r và mã thoát 1 (có %r, mã %s)" % (src.name, msg, text[:80], code))
            else:
                passed += 1

        for src in FILE_TESTS + ARGV_TESTS:
            exp_path = src.with_suffix(".expected")
            if not src.exists() or not exp_path.exists():
                continue
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            args_path = src.with_suffix(".args")
            prog_args = args_path.read_text(encoding="utf-8").split() if args_path.exists() else []
            exit_path = src.with_suffix(".exitcode")
            want_exit = int(exit_path.read_text().strip()) if exit_path.exists() else 0
            out, err, code = run_exe(exe, b"", prog_args)
            if out != read_lf(exp_path) or code != want_exit:
                failures.append("%s: stdout khác *.expected hoặc mã thoát %s, cần %s" % (src.name, code, want_exit))
            else:
                passed += 1

        rl = NATIVE_DIR / "read_line.veldanava"
        stdin_file = NATIVE_DIR / "read_line.stdin"
        if rl.exists() and stdin_file.exists():
            exe = Path(tmp) / "read_line_crlf.exe"
            compile_win(veldanc, rl, exe)
            stdin = read_lf(stdin_file).replace(b"\n", b"\r\n")
            out, err, code = run_exe(exe, stdin)
            if out != read_lf(NATIVE_DIR / "read_line.expected") or code != 0:
                failures.append("read_line với CRLF: kết quả khác bản LF")
            else:
                passed += 1

    # GitHub Actions: mỗi lỗi thành một annotation (đọc được qua API check-runs, không cần tải log).
    gha = os.environ.get("GITHUB_ACTIONS") == "true"
    for f in failures:
        print("FAIL", f)
        if gha:
            print("::error title=windows-native::%s" % f.replace("%", "%25").replace("\n", "%0A").replace("\r", "%0D"))
    print("windows_native: ok %d, lỗi %d" % (passed, len(failures)))
    if gha:
        print("::notice title=windows-native::ok %d, lỗi %d" % (passed, len(failures)))
    return 1 if failures else 0


def _main_guarded():
    try:
        return main()
    except Exception:  # lỗi ngoài dự kiến: vẫn báo qua annotation để đọc được qua API
        import traceback
        tb = traceback.format_exc()
        print(tb)
        if os.environ.get("GITHUB_ACTIONS") == "true":
            print("::error title=windows-native::exception: %s" % tb.replace("%", "%25").replace("\n", "%0A"))
        return 1


if __name__ == "__main__":
    sys.exit(_main_guarded())
