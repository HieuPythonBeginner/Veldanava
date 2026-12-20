#!/usr/bin/env python3
"""Test runner for Veldanava - separates positive and negative tests."""

import subprocess
import sys
import os
from pathlib import Path

# Có thể ghi đè bằng biến môi trường VELDANC (ví dụ: VELDANC=build/veldanc).
VELDANC = Path(os.environ.get("VELDANC", Path(__file__).parent.parent / "build" / "veldanc"))

def run_test(filepath, expect_success=True):
    """Run a single test file and check if result matches expectation."""
    # Tùy chọn cạnh test positive:
    #   <tên>.args     : đối số chương trình (một dòng, cách nhau bằng khoảng trắng), truyền sau "--".
    #   <tên>.exitcode : mã thoát mong đợi (mặc định 0).
    #   <tên>.stdin    : nội dung đưa vào stdin của chương trình (mặc định: rỗng).
    args_path = filepath.with_suffix(".args")
    exit_path = filepath.with_suffix(".exitcode")
    stdin_path = filepath.with_suffix(".stdin")
    prog_args = args_path.read_text(encoding="utf-8").split() if args_path.exists() else []
    cmd = [str(VELDANC), str(filepath)] + (["--"] + prog_args if prog_args else [])
    want_rc = int(exit_path.read_text(encoding="utf-8").strip()) if exit_path.exists() else 0
    stdin_text = stdin_path.read_text(encoding="utf-8") if stdin_path.exists() else ""
    try:
        result = subprocess.run(
            cmd,
            input=stdin_text,
            capture_output=True,
            text=True,
            timeout=10
        )
        # Positive: rc phải bằng mã mong đợi. Negative: rc phải khác 0 (chương trình bị từ chối).
        passed = (result.returncode == want_rc) if expect_success else (result.returncode != 0)

        # Negative: nếu có <tên>.errmsg cạnh test, thông báo lỗi phải chứa nội dung trong đó (bắt lỗi sai lý do).
        errmsg_path = filepath.with_suffix(".errmsg")
        if passed and not expect_success and errmsg_path.exists():
            want_msg = errmsg_path.read_text(encoding="utf-8").strip()
            if want_msg not in (result.stdout + result.stderr):
                print(f"  [FAIL] {filepath.name}: thông báo lỗi không chứa '{want_msg}'")
                print(f"       got: {(result.stdout + result.stderr).strip()[:200]}")
                return False

        # Nếu có <tên>.expected cạnh test positive: so stdout (bỏ dòng "[OK]") để bắt sai âm thầm.
        expected_path = filepath.with_suffix(".expected")
        if passed and expect_success and expected_path.exists():
            got = [l for l in result.stdout.splitlines() if not l.startswith("[OK]")]
            want = expected_path.read_text(encoding="utf-8").splitlines()
            if got != want:
                print(f"  [FAIL] {filepath.name}: stdout khác .expected")
                print(f"       got:      {got}")
                print(f"       expected: {want}")
                return False

        status = "PASS" if passed else "FAIL"
        
        marker = "[OK]" if expect_success else "[ERROR]"
        print(f"  {marker} {filepath.name}")
        if status == "FAIL":
            print(f"       Expected {'success' if expect_success else 'failure'}, got rc={result.returncode}")
            if result.stderr:
                print(f"       stderr: {result.stderr.strip()[:200]}")
        
        return status == "PASS"
    except subprocess.TimeoutExpired:
        print(f"  [TIMEOUT] {filepath.name}")
        return False
    except Exception as e:
        print(f"  [ERROR] {filepath.name}: {e}")
        return False

def check_module_stubs(root):
    """Hàm thư viện có thân stub (chỉ `deliverance <số>;`) phải có bản native đăng ký trong VM.

    Thân stub không bao giờ chạy khi đã có native; nếu thiếu native, lời gọi sẽ trả
    số giả một cách âm thầm. Kiểm tra này bắt đúng trường hợp đó.
    """
    import re
    src = (root / "Veldanava" / "compiler" / "src" / "main.cpp").read_text(encoding="utf-8")
    bad = []
    for f in sorted((root / "modules").glob("*.veldanava")):
        text = f.read_text(encoding="utf-8")
        m = re.search(r"^\s*realm\s+(\w+)\s*:", text, re.M)
        if not m:
            continue
        mod = m.group(1)
        for fm in re.finditer(r"proclaim invoke (\w+)\(.*?\)[^\n]*:\n(.*?)\n    ;", text, re.S):
            name, body = fm.group(1), fm.group(2).strip()
            if re.fullmatch(r"deliverance -?\d+;", body) and f'"{mod}<->{name}"' not in src:
                bad.append(f"{mod}<->{name} ({f.name})")
    if bad:
        print("=== Hàm thư viện là stub nhưng THIẾU native ===")
        for b in bad:
            print(f"  [FAIL] {b}")
    else:
        print("=== Thân stub của thư viện: đều có native ===")
    return not bad


def main():
    tests_dir = Path(__file__).parent
    positive_dir = tests_dir / "positive"
    negative_dir = tests_dir / "negative"
    
    results = {"positive": [], "negative": []}
    
    # Run positive tests
    if positive_dir.exists():
        positive_files = sorted(positive_dir.glob("*.veldanava"))
        print(f"=== Positive tests ({len(positive_files)} files) ===")
        for f in positive_files:
            results["positive"].append(run_test(f, expect_success=True))
    
    # Run negative tests
    if negative_dir.exists():
        negative_files = sorted(negative_dir.glob("*.veldanava"))
        print(f"\n=== Negative tests ({len(negative_files)} files) ===")
        for f in negative_files:
            results["negative"].append(run_test(f, expect_success=False))
    
    # Summary
    total = sum(len(v) for v in results.values())
    passed = sum(sum(v) for v in results.values())
    print(f"\nSUMMARY total={total} pass={passed} fail={total - passed}")
    
    stubs_ok = check_module_stubs(tests_dir.parent)
    if passed == total and stubs_ok:
        print("All tests passed!")
        return 0
    else:
        print(f"{total - passed} test(s) failed")
        return 1

if __name__ == "__main__":
    sys.exit(main())
