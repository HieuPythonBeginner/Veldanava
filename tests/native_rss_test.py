#!/usr/bin/env python3
"""Kiểm thử trả bộ nhớ heap về hệ điều hành (Linux x86-64): đo VmRSS của tiến trình thật.

tests/native_rss/release_rss.veldanava cấp 4 khối 64 MiB, chạm từng trang (RSS ~256 MiB), giải phóng
bằng primordial_release, rồi in "freed" và đợi một dòng trên stdin. Harness đọc VmRSS ở hai mốc
("touched" và "freed") và yêu cầu RSS giảm ít nhất MIN_DROP_MIB.

Chỉ chạy trên Linux (cần /proc/<pid>/status). Biến VELDANC trỏ tới veldanc đã biên dịch.
Không có VELDANC thì thoát với mã 2.
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROGRAM = ROOT / "tests" / "native_rss" / "release_rss.veldanava"
MIN_DROP_MIB = 200  # 256 MiB được chạm, sau khi giải phóng RSS phải giảm ít nhất 200 MiB


def vm_rss_kib(pid):
    with open("/proc/%d/status" % pid, encoding="ascii") as f:
        for line in f:
            if line.startswith("VmRSS:"):
                return int(line.split()[1])
    raise RuntimeError("không đọc được VmRSS")


def main():
    if not sys.platform.startswith("linux"):
        print("SKIP native_rss: chỉ chạy trên Linux (cần /proc)")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        print("Cần biến VELDANC trỏ tới veldanc đã biên dịch.", file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "release_rss"
        p = subprocess.run([veldanc, str(PROGRAM), "--native", "-o", str(exe)],
                           capture_output=True, text=True, timeout=180, cwd=ROOT)
        if p.returncode != 0:
            print("FAIL native_rss: không biên dịch được:", (p.stdout + p.stderr).strip()[-300:])
            return 1
        proc = subprocess.Popen([str(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            def expect(line):
                got = proc.stdout.readline().decode("utf-8", "replace").strip()
                if got != line:
                    raise AssertionError("cần %r, nhận %r" % (line, got))

            expect("touched")
            peak = vm_rss_kib(proc.pid)
            expect("freed")
            after = vm_rss_kib(proc.pid)
            proc.stdin.write(b"\n")
            proc.stdin.flush()
            expect("done")
            rc = proc.wait(timeout=60)
        except (AssertionError, subprocess.TimeoutExpired) as e:
            proc.kill()
            print("FAIL native_rss:", e, proc.stderr.read()[:300])
            return 1
    drop_mib = (peak - after) / 1024.0
    print("native_rss: RSS đỉnh %d KiB, sau giải phóng %d KiB, giảm %.0f MiB, mã thoát %d"
          % (peak, after, drop_mib, rc))
    if rc != 0 or drop_mib < MIN_DROP_MIB:
        print("FAIL native_rss: cần giảm >= %d MiB và mã thoát 0" % MIN_DROP_MIB)
        return 1
    print("native_rss: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
