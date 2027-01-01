#!/usr/bin/env python3
"""So sánh bộ sinh mã tự chủ với C++ trên các ca tests/native (giai đoạn 5, đang làm).

Với mỗi tests/native/<ca>.veldanava:
  1. C++: veldanc <ca>.veldanava --native -o cpp.elf
  2. Tự chủ: cg.veldanava.bin <ca>.veldanava vel.elf   (bản ghép bằng build_gen.py)
  3. Phải giống hệt từng byte; chạy vel.elf (stdin = <ca>.stdin nếu có) và so với <ca>.expected.
Cách dùng (từ gốc repo): VELDANC=/đường/veldanc python3 selfhost/native/check_gen.py <tệp cg.veldanava.bin>

Đích Windows: CHECK_TARGET=windows-x64 python3 selfhost/native/check_gen.py <tệp cg.veldanava.bin>
  Mọi ca (tests/native, tests/native_ffi_windows, tests/native_ffi_windows_mock, tests/positive) phải cho .exe giống C++
  từng byte. Không chạy .exe (môi trường Linux); kiểm đầu ra bằng tests/windows_test.py.
"""
import os, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VELDANC = os.environ.get("VELDANC", "veldanc")
GEN = sys.argv[1]
# Hai thư mục: tests/native (ca thường) và tests/native_ffi (ELF động có libc, FFI).
WIN = os.environ.get("CHECK_TARGET") == "windows-x64"
DIRS = ["tests/native", "tests/native_ffi_windows", "tests/native_ffi_windows_mock", "tests/positive"] if WIN else ["tests/native", "tests/native_ffi"]
TGT = ["--target", "windows-x64"] if WIN else []
EXT = ".exe" if WIN else ".elf"
CASES = sorted((d, f[:-len(".veldanava")]) for d in DIRS for f in os.listdir(os.path.join(ROOT, d)) if f.endswith(".veldanava"))
only = sys.argv[2:]  # tùy chọn: lọc theo tên ca
# Tập ca bỏ qua có chủ đích: rỗng, mọi ca tests/native phải khớp từng byte với C++.
# float_*: bộ sinh tự chủ chưa có số thực (cần đổi chuỗi thập phân sang bit float đúng làm tròn); C++ đã có.
KNOWN_GAPS = set()
ok = bad = 0
tmp = tempfile.mkdtemp(prefix="cgchk_")
for tdir, name in CASES:
    if only and name not in only:
        continue
    if name in KNOWN_GAPS:
        print(f"[bỏ qua có chủ đích] {name}: selfhost chưa hỗ trợ"); continue
    src = os.path.join(tdir, name + ".veldanava")
    cpp = os.path.join(tmp, name + ".cpp" + EXT)
    vel = os.path.join(tmp, name + ".vel" + EXT)
    r1 = subprocess.run([VELDANC, src, "--native", *TGT, "-o", cpp], cwd=ROOT, capture_output=True, text=True, timeout=300)
    if r1.returncode != 0:
        print(f"[bỏ qua] {name}: C++ không biên dịch được"); continue
    r2 = subprocess.run([GEN, src, "--native", *TGT, "-o", vel], cwd=ROOT, capture_output=True, text=True, timeout=300)
    if r2.returncode != 0 or not os.path.exists(vel):
        bad += 1; print(f"[LỖI] {name}: bộ sinh mã thoát {r2.returncode}: {(r2.stdout + r2.stderr).strip()[:200]}"); continue
    a = open(cpp, "rb").read(); b = open(vel, "rb").read()
    if a != b:
        bad += 1
        first = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
        print(f"[KHÁC] {name}: cpp {len(a)} byte, vel {len(b)} byte, lệch tại {first}"); continue
    if WIN:
        ok += 1; print(f"[khớp exe] {name} ({len(a)} byte)"); continue
    stdin_path = os.path.join(ROOT, tdir, name + ".stdin")
    stdin = open(stdin_path, "rb").read() if os.path.exists(stdin_path) else b""
    os.chmod(vel, 0o755)
    env = None
    helper = os.path.join(ROOT, tdir, name + ".c")  # thư viện C phụ của ca FFI (nạp bằng LD_PRELOAD)
    if os.path.exists(helper):
        lib = os.path.join(tmp, name + "_helper.so")
        subprocess.run(["gcc", "-shared", "-fPIC", "-O0", "-o", lib, helper], check=True, timeout=60)
        env = dict(os.environ, LD_PRELOAD=lib)
    r3 = subprocess.run([vel], input=stdin, capture_output=True, cwd=ROOT, timeout=60, env=env)
    expected = open(os.path.join(ROOT, tdir, name + ".expected"), "rb").read()
    if r3.stdout == expected:
        ok += 1; print(f"[khớp] {name} ({len(a)} byte)")
    else:
        bad += 1; print(f"[ĐẦU RA] {name}: ELF giống C++ nhưng đầu ra khác expected")
print(f"tổng: khớp {ok}, lỗi {bad}")
sys.exit(0 if bad == 0 else 1)
