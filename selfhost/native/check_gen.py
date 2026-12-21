#!/usr/bin/env python3
"""So sánh bộ sinh mã tự chủ với C++ trên các ca tests/native (giai đoạn 5, đang làm).

Với mỗi tests/native/<ca>.veldanava:
  1. C++: veldanc <ca>.veldanava --native -o cpp.elf
  2. Tự chủ: cg.veldanava.bin <ca>.veldanava vel.elf   (bản ghép bằng build_gen.py)
  3. Phải giống hệt từng byte; chạy vel.elf (stdin = <ca>.stdin nếu có) và so với <ca>.expected.
Cách dùng (từ gốc repo): VELDANC=/đường/veldanc python3 selfhost/native/check_gen.py <tệp cg.veldanava.bin>
"""
import os, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VELDANC = os.environ.get("VELDANC", "veldanc")
GEN = sys.argv[1]
CASES = sorted(f[:-len(".veldanava")] for f in os.listdir(os.path.join(ROOT, "tests/native")) if f.endswith(".veldanava"))
only = sys.argv[2:]  # tùy chọn: lọc theo tên ca
# Khoảng trống đã biết: bộ sinh mã selfhost chưa hỗ trợ trả về mảng cục bộ theo giá trị (copy_to_caller)
# và chưa có giới hạn bộ nhớ tĩnh (cap_*) của C++.
# C++ đã có; port sang selfhost là việc riêng. Các ca này bị bỏ qua có chủ đích và được báo rõ khi chạy.
KNOWN_GAPS = {"return_local_array", "return_local_len_mismatch", "return_local_stmt_call", "cap_array_over", "cap_frame_bytes"}
ok = bad = 0
tmp = tempfile.mkdtemp(prefix="cgchk_")
for name in CASES:
    if only and name not in only:
        continue
    if name in KNOWN_GAPS:
        print(f"[bỏ qua có chủ đích] {name}: selfhost chưa hỗ trợ"); continue
    src = os.path.join("tests/native", name + ".veldanava")
    cpp = os.path.join(tmp, name + ".cpp.elf")
    vel = os.path.join(tmp, name + ".vel.elf")
    r1 = subprocess.run([VELDANC, src, "--native", "-o", cpp], cwd=ROOT, capture_output=True, text=True, timeout=300)
    if r1.returncode != 0:
        print(f"[bỏ qua] {name}: C++ không biên dịch được"); continue
    r2 = subprocess.run([GEN, src, vel], cwd=ROOT, capture_output=True, text=True, timeout=300)
    if r2.returncode != 0 or not os.path.exists(vel):
        bad += 1; print(f"[LỖI] {name}: bộ sinh mã thoát {r2.returncode}: {(r2.stdout + r2.stderr).strip()[:200]}"); continue
    a = open(cpp, "rb").read(); b = open(vel, "rb").read()
    if a != b:
        bad += 1
        first = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
        print(f"[KHÁC] {name}: cpp {len(a)} byte, vel {len(b)} byte, lệch tại {first}"); continue
    stdin_path = os.path.join(ROOT, "tests/native", name + ".stdin")
    stdin = open(stdin_path, "rb").read() if os.path.exists(stdin_path) else b""
    os.chmod(vel, 0o755)
    r3 = subprocess.run([vel], input=stdin, capture_output=True, cwd=ROOT, timeout=60)
    expected = open(os.path.join(ROOT, "tests/native", name + ".expected"), "rb").read()
    if r3.stdout == expected:
        ok += 1; print(f"[khớp] {name} ({len(a)} byte)")
    else:
        bad += 1; print(f"[ĐẦU RA] {name}: ELF giống C++ nhưng đầu ra khác expected")
print(f"tổng: khớp {ok}, lỗi {bad}")
sys.exit(0 if bad == 0 else 1)
