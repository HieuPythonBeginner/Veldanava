#!/usr/bin/env python3
"""Đối chiếu Incorporate module người dùng: G2 (cg_main tự host) với veldanc (C++).

Mỗi ca trong selfhost/native/usermod/cases/ được chạy trong thư mục tạm có modules/ gồm
modules/ của repo (math, chain, ...) và selfhost/native/usermod/modules/ (module thử).
So sánh: mã thoát; với ca thành công, ELF từng byte và đầu ra khi chạy.

Cách dùng (từ gốc repo):
  VELDANC=/đường/veldanc GEN=/đường/g2.elf python3 selfhost/native/check_usermod.py
"""
import glob
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
HERE = Path(__file__).resolve().parent / "usermod"


def run(cmd, cwd):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=600)
    return r


def main() -> int:
    veldanc = os.environ.get("VELDANC")
    gen = os.environ.get("GEN")
    if not veldanc or not gen:
        sys.exit("cần đặt VELDANC và GEN")
    bad = 0
    cases = sorted(glob.glob(str(HERE / "cases" / "*.veldanava")))
    for case in cases:
        name = Path(case).stem
        with tempfile.TemporaryDirectory() as td:
            mods = Path(td) / "modules"
            shutil.copytree(ROOT / "modules", mods)
            for f in (HERE / "modules").glob("*.veldanava"):
                shutil.copy(f, mods / f.name)
            main_src = Path(td) / "main.veldanava"
            shutil.copy(case, main_src)
            c_elf = Path(td) / "c.elf"
            v_elf = Path(td) / "v.elf"
            rc_c = run([veldanc, "main.veldanava", "--native", "-o", str(c_elf)], td)
            rc_v = run([gen, "main.veldanava", str(v_elf)], td)
            ok = (rc_c.returncode == rc_v.returncode)
            detail = f"rc C++={rc_c.returncode} G2={rc_v.returncode}"
            if ok and rc_c.returncode == 0:
                same = c_elf.read_bytes() == v_elf.read_bytes()
                out_c = run([str(c_elf)], td)
                out_v = run([str(v_elf)], td)
                ok = same and out_c.stdout == out_v.stdout and out_c.returncode == out_v.returncode
                detail += f", ELF {'giống' if same else 'KHÁC'}, đầu ra {'giống' if out_c.stdout == out_v.stdout else 'KHÁC'}"
            print(f"[{'khớp' if ok else 'LỆCH'}] {name}: {detail}")
            if not ok:
                bad += 1
    print(f"tổng: {len(cases)} ca, lệch {bad}")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
