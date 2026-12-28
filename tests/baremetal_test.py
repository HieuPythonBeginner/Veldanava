#!/usr/bin/env python3
"""Kiểm thử baremetal-x64: biên dịch bằng `veldanc --native --target baremetal-x64`, chạy ELF trong Unicorn.

- tests/native/*.veldanava có *.expected: stdout phải khớp từng byte với *.expected (dừng bằng HLT).
  Nếu có *.stdin thì đưa vào cổng serial. Hết stdin thì cổng serial trả Ctrl-D (EOF như tty).
- Builtin cần hệ điều hành (file, đối số dòng lệnh) phải bị từ chối lúc biên dịch với [NATIVE ERROR].

Mô phỏng: cổng serial COM1 (0x3F8 dữ liệu, 0x3FD trạng thái). Mọi lệnh syscall là lỗi.
Cần thư viện `unicorn` (pip install unicorn). Không có thì bỏ qua với thông báo.
Trình biên dịch lấy từ biến môi trường VELDANC (giống native_test.py).
"""
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NATIVE_DIR = ROOT / "tests" / "native"

PAGE = 0x1000
COM1 = 0x3F8
LSR = 0x3FD
MAX_INSN = 200_000_000

# Builtin cần hệ điều hành: phải bị từ chối khi nhắm baremetal-x64.
OS_ONLY_TESTS = ["heap_inscribe", "../positive/test_argv_bytes", "../positive/test_io_stdlib"]
OS_ONLY_STEMS = {"heap_inscribe"}  # nằm trong tests/native nhưng cần hệ điều hành
# Ca nặng chỉ chạy native (Linux, Windows CI thật): 40 triệu vòng vượt MAX_INSN khi mô phỏng.
EMU_SKIP_STEMS = {"heap_header_reuse_40m"}


def emulate(elf_path, stdin: bytes):
    """Trả (stdout_bytes, halted, error_text)."""
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_PROT_ALL, UC_HOOK_INSN, UC_HOOK_CODE
    from unicorn.x86_const import UC_X86_INS_IN, UC_X86_INS_OUT, UC_X86_REG_RSP

    data = Path(elf_path).read_bytes()
    assert data[:4] == b"\x7fELF" and data[4] == 2, "không phải ELF64"
    entry = struct.unpack_from("<Q", data, 24)[0]
    phoff = struct.unpack_from("<Q", data, 32)[0]
    phnum = struct.unpack_from("<H", data, 56)[0]
    segs = []
    for i in range(phnum):
        p_type, _, p_off, p_vaddr, _, p_filesz, p_memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + 56 * i)
        if p_type == 1:  # PT_LOAD
            segs.append((p_off, p_vaddr, p_filesz, p_memsz))

    mu = Uc(UC_ARCH_X86, UC_MODE_64)
    lo = min(v for _, v, _, _ in segs) & ~(PAGE - 1)
    hi = (max(v + m for _, v, _, m in segs) + PAGE - 1) & ~(PAGE - 1)
    mu.mem_map(lo, hi - lo, UC_PROT_ALL)
    for off, va, fs, _ in segs:
        mu.mem_write(va, data[off:off + fs])

    out = bytearray()
    inq = bytearray(stdin)
    state = {"halt": False, "bad": None, "count": 0}

    def on_in(uc, port, size, user):
        if port == LSR:
            return 0x21  # luôn báo có dữ liệu (đã có Ctrl-D khi hết)
        if port == COM1:
            return inq.pop(0) if inq else 0x04
        state["bad"] = "IN cổng lạ %s" % hex(port)
        uc.emu_stop()
        return 0xFF

    def on_out(uc, port, size, value, user):
        if port == COM1:
            out.append(value & 0xFF)
        else:
            state["bad"] = "OUT cổng lạ %s" % hex(port)
            uc.emu_stop()

    def on_code(uc, addr, size, user):
        state["count"] += 1
        if state["count"] > MAX_INSN:
            state["bad"] = "quá nhiều lệnh"
            uc.emu_stop()
            return
        if bytes(uc.mem_read(addr, 2)) == b"\x0f\x05":
            state["bad"] = "lệnh syscall trên baremetal"
            uc.emu_stop()

    mu.hook_add(UC_HOOK_INSN, on_in, None, 1, 0, UC_X86_INS_IN)
    mu.hook_add(UC_HOOK_INSN, on_out, None, 1, 0, UC_X86_INS_OUT)
    mu.hook_add(UC_HOOK_CODE, on_code)
    mu.reg_write(UC_X86_REG_RSP, hi - 8)
    err = None
    try:
        mu.emu_start(entry, 0, timeout=0)
    except Exception as e:  # lệnh không hợp lệ hoặc truy cập bộ nhớ sai
        err = str(e)
    if err is None and state["bad"] is None:
        state["halt"] = True  # HLT: unicorn kết thúc emu_start không lỗi
    return bytes(out), state["halt"], state["bad"] or err


def main():
    try:
        import unicorn  # noqa: F401
    except ImportError:
        print("SKIP baremetal: chưa cài unicorn (pip install unicorn)")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        print("Cần biến VELDANC trỏ tới veldanc đã biên dịch.", file=sys.stderr)
        return 2

    failures = []
    passed = 0
    with tempfile.TemporaryDirectory() as tmp:
        for src in sorted(NATIVE_DIR.glob("*.veldanava")):
            exp_path = src.with_suffix(".expected")
            if not exp_path.exists() or src.stem in OS_ONLY_STEMS or src.stem in EMU_SKIP_STEMS:
                continue
            elf = Path(tmp) / (src.stem + ".elf")
            p = subprocess.run([veldanc, str(src), "--native", "--target", "baremetal-x64", "-o", str(elf)],
                               capture_output=True, text=True, timeout=120, cwd=ROOT)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            stdin_path = src.with_suffix(".stdin")
            stdin = stdin_path.read_bytes() if stdin_path.exists() else b""
            out, halted, bad = emulate(elf, stdin)
            if not halted:
                failures.append("%s: không dừng bằng HLT (%s)" % (src.name, bad))
            elif out != exp_path.read_bytes():
                failures.append("%s: stdout khác *.expected" % src.name)
            else:
                passed += 1

        for name in OS_ONLY_TESTS:
            src = (NATIVE_DIR / (name + ".veldanava")).resolve()
            if not src.exists():
                continue
            elf = Path(tmp) / "reject.elf"
            p = subprocess.run([veldanc, str(src), "--native", "--target", "baremetal-x64", "-o", str(elf)],
                               capture_output=True, text=True, timeout=120, cwd=ROOT)
            if p.returncode == 0 or "[NATIVE ERROR]" not in (p.stdout + p.stderr):
                failures.append("%s: phải bị từ chối lúc biên dịch" % src.name)
            else:
                passed += 1

        # Ca use-after-free (tests/native_errors/runtime_uaf_*): thông báo phải xuất hiện khi chạy.
        for src in sorted((ROOT / "tests" / "native_errors").glob("runtime_uaf_*.veldanava")):
            exp_path = src.with_suffix(".expected")
            elf = Path(tmp) / (src.stem + ".elf")
            p = subprocess.run([veldanc, str(src), "--native", "--target", "baremetal-x64", "-o", str(elf)],
                               capture_output=True, text=True, timeout=120, cwd=ROOT)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            out, halted, bad = emulate(elf, b"")
            msg = exp_path.read_text(encoding="utf-8").strip()
            if not halted or msg not in out.decode("utf-8", "replace"):
                failures.append("%s: cần thông báo %r (có %r, %s)" % (src.name, msg, out[:80], bad))
            else:
                passed += 1

    for f in failures:
        print("FAIL", f)
    print("baremetal: ok %d, lỗi %d" % (passed, len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
