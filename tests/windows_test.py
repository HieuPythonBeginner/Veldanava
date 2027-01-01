#!/usr/bin/env python3
"""Kiểm thử windows-x64: biên dịch bằng `veldanc --native --target windows-x64`, chạy PE trong Unicorn.

- Bảng import kernel32 được điền bằng stub Python (GetStdHandle, WriteFile, ReadFile, ExitProcess,
  VirtualAlloc, VirtualFree, CreateFileA, CloseHandle, SetFilePointerEx, GetCommandLineA) theo ABI
  Windows x64, đóng vai trò của loader. Bảng FFI (abs, labs, llabs, putchar, rand, srand, fflush, getpid,
  htonl) nằm trong ucrtbase.dll và ws2_32.dll; mô phỏng đọc mọi descriptor và kiểm DLL của từng hàm.
- tests/native_ffi_windows/*.veldanava: FFI Windows, stdout phải khớp (fflush sau mỗi lời gọi C).
  tests/native_ffi_windows_errors: foreign ngoài bảng phải bị từ chối khi biên dịch.
- tests/native/*.veldanava có *.expected: stdout phải khớp từng byte, mã thoát phải là 0.
  Ca lỗi lúc chạy (tests/native_errors) phải có mã thoát 1 và thông báo khớp.
- Builtin file và đối số dòng lệnh chạy được trên windows-x64 (ca có *.args, *.exitcode).
- Thêm một ca: read_line với đầu vào CRLF (console Windows) phải cho cùng kết quả.

Không chạy được trên Windows thật ở đây; đây là kiểm chứng bằng mô phỏng và kiểm định cấu trúc PE.
Cần thư viện `unicorn`. Không có thì bỏ qua với thông báo. Trình biên dịch lấy từ biến VELDANC.
"""
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NATIVE_DIR = ROOT / "tests" / "native"
FFI_WIN_DIR = ROOT / "tests" / "native_ffi_windows"
FFI_WIN_ERR_DIR = ROOT / "tests" / "native_ffi_windows_errors"
# Chỉ mô phỏng (Unicorn): ca có kết quả khác Windows thật (socket giả) không nằm trong tests/native_ffi_windows.
FFI_WIN_MOCK_DIR = ROOT / "tests" / "native_ffi_windows_mock"
ERROR_DIR = ROOT / "tests" / "native_errors"
# Ca đọc/ghi tệp thật (không nằm trong tests/native): phải khớp .expected.
FILE_TESTS = [ROOT / "tests" / "positive" / "test_io_stdlib.veldanava"]
# Ca đối số dòng lệnh: .args truyền vào dòng lệnh (GetCommandLineA), .exitcode là mã thoát mong đợi.
ARGV_TESTS = [ROOT / "tests" / "positive" / "test_argv_bytes.veldanava"]


import struct
import sys

from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_PROT_ALL, UC_PROT_READ, UC_PROT_WRITE, UC_PROT_EXEC, UC_HOOK_CODE, UC_ERR_OK
from unicorn.x86_const import UC_X86_REG_RSP, UC_X86_REG_RIP, UC_X86_REG_RAX, UC_X86_REG_RCX, \
    UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_R9

PAGE = 0x1000
STUB = 0x70000000
KERNEL32_FUNCS = ['GetStdHandle', 'WriteFile', 'ReadFile', 'ExitProcess', 'VirtualAlloc', 'VirtualFree',
                  'CreateFileA', 'CloseHandle', 'SetFilePointerEx', 'GetCommandLineA']
# Hàm FFI (bảng kWinFfi trong native_codegen.cpp) và DLL tương ứng.
FFI_FUNCS = {'abs': 'ucrtbase.dll', 'labs': 'ucrtbase.dll', 'llabs': 'ucrtbase.dll', 'putchar': 'ucrtbase.dll',
             'rand': 'ucrtbase.dll', 'srand': 'ucrtbase.dll', 'fflush': 'ucrtbase.dll', '_getpid': 'ucrtbase.dll',
             'htonl': 'ws2_32.dll', 'setsockopt': 'ws2_32.dll', '_setmode': 'ucrtbase.dll',
             'MulDiv': 'kernel32.dll'}  # MulDiv: foreign "kernel32.dll" (khai báo DLL, không trong bảng kWinFfi)
# Hàm ngoài bảng FFI, khai báo bằng foreign "tên.dll" (mỗi DLL một hàm; không nằm trong kWinFfi).
OUTSIDE_FUNCS = {'toupper': 'ucrtbase.dll', 'tolower': 'msvcrt.dll'}
STUB_FUNCS = KERNEL32_FUNCS + list(FFI_FUNCS) + list(OUTSIDE_FUNCS)
DLL_OF = {**{f: 'kernel32.dll' for f in KERNEL32_FUNCS}, **FFI_FUNCS, **OUTSIDE_FUNCS}
CMD_BASE = 0x60000000  # chuỗi dòng lệnh do GetCommandLineA trả về
INVALID_HANDLE = 0xFFFFFFFFFFFFFFFF
STDIN_H, STDOUT_H, STDERR_H = 0x11, 0x12, 0x13
STACK_TOP = 0x7F000000
STACK_SIZE = 1 << 20
VA_NEXT = 0x40000000


# Ca nặng chỉ chạy native (Linux, Windows CI thật): vượt ngân sách lệnh khi mô phỏng.
EMU_SKIP_STEMS = {"heap_header_reuse_40m", "float_exact_print"}  # float_exact_print: ~5 triệu lệnh mỗi số, vượt ngân sách mô phỏng


def run(path, stdin=b'', max_insn=200_000_000, cmdline=b''):
    data = open(path, 'rb').read()
    assert data[:2] == b'MZ', 'không phải PE'
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    assert data[pe:pe + 4] == b'PE\0\0', 'thiếu chữ ký PE'
    machine, nsec, _, _, _, optsz, _ = struct.unpack_from('<HHIIIHH', data, pe + 4)
    assert machine == 0x8664 and optsz == 240, 'không phải PE32+ x64'
    opt = pe + 24
    magic = struct.unpack_from('<H', data, opt)[0]
    assert magic == 0x20B
    image_base = struct.unpack_from('<Q', data, opt + 24)[0]
    entry_rva = struct.unpack_from('<I', data, opt + 16)[0]
    size_of_image = struct.unpack_from('<I', data, opt + 56)[0]
    imp_rva, imp_size = struct.unpack_from('<II', data, opt + 112 + 8)
    sec0 = opt + optsz
    sections = section_table(data)

    mu = Uc(UC_ARCH_X86, UC_MODE_64)
    # Mỗi section có quyền riêng (đúng như loader): ghi vào .text hoặc chạy .bss/.idata sẽ lỗi.
    mu.mem_map(image_base, PAGE, UC_PROT_READ)  # header
    for name, vsize, vaddr, rawsize, rawptr, chars in sections:
        prot = ((UC_PROT_READ if chars & 0x40000000 else 0) | (UC_PROT_WRITE if chars & 0x80000000 else 0)
                | (UC_PROT_EXEC if chars & 0x20000000 else 0))
        mu.mem_map(image_base + vaddr, (max(vsize, 1) + PAGE - 1) & ~(PAGE - 1), prot)
        n = min(rawsize, vsize)
        mu.mem_write(image_base + vaddr, data[rawptr:rawptr + n])
    mu.mem_write(image_base, data[:0x200])
    # Bảng import: IDT -> ILT/IAT. Điền IAT bằng địa chỉ stub (đóng vai loader).
    # Mọi descriptor trong IDT (kernel32 trước, rồi DLL FFI); IDT kết thúc bằng descriptor rỗng.
    imported = {}
    dlls_seen = []
    d = 0
    while True:
        idt = image_base + imp_rva + 20 * d
        oft, _, _, name_rva, first_thunk = struct.unpack('<IIIII', bytes(mu.mem_read(idt, 20)))
        if oft == 0 and name_rva == 0 and first_thunk == 0:
            break
        dll = bytes(mu.mem_read(image_base + name_rva, 32)).split(b'\0')[0].decode().lower()
        dlls_seen.append(dll)
        k = 0
        while True:
            thunk = image_base + first_thunk + 8 * k
            val = struct.unpack('<Q', bytes(mu.mem_read(thunk, 8)))[0]
            if val == 0:
                break
            hn = image_base + (val & 0x7FFFFFFF)
            fname = bytes(mu.mem_read(hn + 2, 64)).split(b'\0')[0].decode()
            assert fname in DLL_OF, 'hàm import lạ: ' + fname
            assert DLL_OF[fname] == dll, 'hàm %s nằm trong %s, không phải %s' % (fname, DLL_OF[fname], dll)
            stub = STUB + 16 * STUB_FUNCS.index(fname)
            mu.mem_write(thunk, struct.pack('<Q', stub))
            imported[fname] = stub
            k += 1
        d += 1
    assert dlls_seen and dlls_seen[0] == 'kernel32.dll', 'DLL lạ: ' + str(dlls_seen)
    assert set(dlls_seen) <= {'kernel32.dll', 'ucrtbase.dll', 'ws2_32.dll', 'msvcrt.dll'}, 'DLL lạ: ' + str(dlls_seen)

    mu.mem_map(STUB, PAGE, UC_PROT_ALL)
    mu.mem_write(STUB, b'\xC3' * PAGE)
    mu.mem_map(STACK_TOP - STACK_SIZE, STACK_SIZE, UC_PROT_ALL)
    cmd_len = (len(cmdline) + 1 + PAGE - 1) & ~(PAGE - 1)
    mu.mem_map(CMD_BASE, cmd_len, UC_PROT_ALL)
    mu.mem_write(CMD_BASE, cmdline + b'\0')

    out = bytearray()
    inq = bytearray(stdin)
    st = {'va': VA_NEXT, 'written_bytes': 0, 'calls': {}, 'unsupported': None, 'exit': None,
          'files': {}, 'next_h': 0x100, 'crt': bytearray(), 'rand': 1}

    def read_cstr(uc, addr):
        out_b = bytearray()
        while True:
            c = bytes(uc.mem_read(addr + len(out_b), 1))
            if c == b'\0':
                return out_b.decode('utf-8', 'replace')
            out_b.extend(c)

    def open_file(path, access, disp):
        # Tệp thật trên máy chạy kiểm thử; quy ước disposition của CreateFileA.
        exists = os.path.exists(path)
        want_w = bool(access & 0x40000000)
        try:
            if disp == 2:
                f = open(path, 'w+b')
            elif disp == 3:
                if not exists:
                    return INVALID_HANDLE
                f = open(path, 'r+b' if want_w else 'rb')
            elif disp == 4:
                f = open(path, 'r+b' if (exists and want_w) else ('rb' if exists else 'w+b'))
            elif disp == 5:
                if not exists:
                    return INVALID_HANDLE
                f = open(path, 'r+b')
                f.truncate(0)
            else:
                return INVALID_HANDLE
        except OSError:
            return INVALID_HANDLE
        h = st['next_h']
        st['next_h'] += 4
        st['files'][h] = f
        return h

    def arg(uc, n):
        """Tham số thứ n (0-based) theo ABI Windows x64, lúc vừa vào stub."""
        if n == 0:
            return uc.reg_read(UC_X86_REG_RCX)
        if n == 1:
            return uc.reg_read(UC_X86_REG_RDX)
        if n == 2:
            return uc.reg_read(UC_X86_REG_R8)
        if n == 3:
            return uc.reg_read(UC_X86_REG_R9)
        rsp = uc.reg_read(UC_X86_REG_RSP)
        return struct.unpack('<Q', bytes(uc.mem_read(rsp + 8 * (n + 1), 8)))[0]

    def ret(uc, value):
        rsp = uc.reg_read(UC_X86_REG_RSP)
        uc.reg_write(UC_X86_REG_RAX, value & 0xFFFFFFFFFFFFFFFF)
        uc.reg_write(UC_X86_REG_RIP, struct.unpack('<Q', bytes(uc.mem_read(rsp, 8)))[0])
        uc.reg_write(UC_X86_REG_RSP, rsp + 8)

    def on_stub(uc, addr, size, user):
        if not (STUB <= addr < STUB + PAGE):
            return
        idx = (addr - STUB) // 16
        name = STUB_FUNCS[idx]
        st['calls'][name] = st['calls'].get(name, 0) + 1
        if name == 'GetStdHandle':
            n = arg(uc, 0) & 0xFFFFFFFF
            h = {0xFFFFFFF6: STDIN_H, 0xFFFFFFF5: STDOUT_H, 0xFFFFFFF4: STDERR_H}.get(n)
            ret(uc, h if h is not None else INVALID_HANDLE)
        elif name == 'WriteFile':
            h, buf, n, pw = arg(uc, 0), arg(uc, 1), arg(uc, 2) & 0xFFFFFFFF, arg(uc, 3)
            data = bytes(uc.mem_read(buf, n))
            if h in st['files']:
                try:
                    st['files'][h].write(data)
                except OSError:
                    ret(uc, 0)
                    return
            elif h in (STDOUT_H, STDERR_H):
                out.extend(data)
            else:
                st['unsupported'] = 'WriteFile trên handle lạ %x' % h
                ret(uc, 0)
                return
            if pw:
                uc.mem_write(pw, struct.pack('<I', n))
            ret(uc, 1)
        elif name == 'ReadFile':
            h, buf, n, pr = arg(uc, 0), arg(uc, 1), arg(uc, 2) & 0xFFFFFFFF, arg(uc, 3)
            if h in st['files']:
                chunk = st['files'][h].read(n)
            elif h == STDIN_H:
                chunk = bytes(inq[:n])
                del inq[:n]
            else:
                st['unsupported'] = 'ReadFile trên handle lạ'
                ret(uc, 0)
                return
            if chunk:
                uc.mem_write(buf, chunk)
            if pr:
                uc.mem_write(pr, struct.pack('<I', len(chunk)))
            ret(uc, 1)  # EOF: TRUE với 0 byte, như đường ống/tệp
        elif name in FFI_FUNCS or name in OUTSIDE_FUNCS:
            # CRT: stdout của CRT được đệm (putchar vào bộ đệm, chỉ ra khi fflush), như ucrtbase khi không phải console.
            a0 = arg(uc, 0)
            if name == 'abs' or name == 'labs':
                v = a0 & 0xFFFFFFFF
                v = v - (1 << 32) if v >= (1 << 31) else v
                ret(uc, abs(v) & 0xFFFFFFFF)
            elif name == 'llabs':
                v = a0 if a0 < (1 << 63) else a0 - (1 << 64)
                ret(uc, abs(v) & 0xFFFFFFFFFFFFFFFF)
            elif name == 'putchar':
                # Chế độ text của CRT (mặc định): '\n' thành '\r\n'; sau _setmode(1, _O_BINARY) thì ghi thẳng.
                if (a0 & 0xFF) == 10 and not st.get('crt_binary'):
                    st['crt'].append(13)
                st['crt'].append(a0 & 0xFF)
                ret(uc, a0 & 0xFF)
            elif name == '_setmode':
                st['crt_binary'] = (arg(uc, 1) & 0xFFFFFFFF) == 0x8000
                ret(uc, 0x4000)  # mode trước đó: text
            elif name == 'MulDiv':
                # Kết quả int32 nằm ở eax; phần trên của rax để rác (0xDEAD...) để kiểm mở rộng dấu của codegen.
                def s32(v):
                    v &= 0xFFFFFFFF
                    return v - (1 << 32) if v >= (1 << 31) else v
                r = s32(arg(uc, 0)) * s32(arg(uc, 1)) // s32(arg(uc, 2))
                ret(uc, 0xDEAD00000000 | (r & 0xFFFFFFFF))
            elif name == 'setsockopt':
                # Socket giả 0x7FFFFFFF (chỉ tests/native_ffi_windows_mock): trả đối số 5 để kiểm vị trí [rsp+32].
                # Socket khác: SOCKET_ERROR (-1), như Windows khi socket không hợp lệ.
                if a0 == 0x7FFFFFFF:
                    ret(uc, arg(uc, 4) & 0xFFFFFFFF)
                else:
                    ret(uc, 0xFFFFFFFF)
            elif name == 'fflush':
                out.extend(st['crt'])
                st['crt'].clear()
                ret(uc, 0)
            elif name == 'srand':
                st['rand'] = a0 & 0xFFFFFFFF
                ret(uc, 0)
            elif name == 'rand':
                st['rand'] = (st['rand'] * 214013 + 2531011) & 0xFFFFFFFF
                ret(uc, (st['rand'] >> 16) & 0x7FFF)
            elif name == '_getpid':
                ret(uc, 4242)
            elif name == 'htonl':
                ret(uc, int.from_bytes((a0 & 0xFFFFFFFF).to_bytes(4, 'little'), 'big'))
            elif name == 'toupper':
                c = a0 & 0xFFFFFFFF
                ret(uc, c - 32 if 97 <= c <= 122 else c)
            elif name == 'tolower':
                c = a0 & 0xFFFFFFFF
                ret(uc, c + 32 if 65 <= c <= 90 else c)
        elif name == 'ExitProcess':
            if st['crt']:
                # ExitProcess không đẩy bộ đệm CRT ra: dữ liệu còn lại sẽ mất trên máy thật.
                st['unsupported'] = 'thoát khi còn %d byte CRT chưa fflush' % len(st['crt'])
            st['exit'] = arg(uc, 0) & 0xFFFFFFFF
            uc.emu_stop()
        elif name == 'VirtualAlloc' and (arg(uc, 2) & 0xFFFFFFFF) == 0x80000:
            # MEM_RESET: trang trong vùng đã cấp vẫn được cam kết, nội dung bị bỏ.
            # Mô phỏng ghi mẫu 0xAB (không phải 0) để mọi lần đọc lại trang đã trả đều lộ ra.
            addr, size = arg(uc, 0), arg(uc, 1)
            owner = [b for b, sz in st.get('regions', {}).items() if b <= addr and addr + size <= b + sz]
            if (arg(uc, 3) & 0xFFFFFFFF) != 4 or size <= 0 or addr % PAGE or size % PAGE or not owner:
                st['unsupported'] = 'VirtualAlloc MEM_RESET tham số lạ'
                ret(uc, 0)
                return
            uc.mem_write(addr, b'\xAB' * size)
            st.setdefault('reset', []).append((addr, size))
            ret(uc, addr)
        elif name == 'VirtualAlloc':
            size = arg(uc, 1)
            if arg(uc, 0) != 0 or (arg(uc, 2) & 0xFFFFFFFF) != 0x3000 or (arg(uc, 3) & 0xFFFFFFFF) != 4:
                st['unsupported'] = 'VirtualAlloc tham số lạ'
                ret(uc, 0)
                return
            size = (size + PAGE - 1) & ~(PAGE - 1)
            freed = st.setdefault('freed', {}).get(size, [])
            if freed:
                base = freed.pop()  # tái sử dụng vùng đã giải phóng (như hệ điều hành)
            else:
                base = st['va']
                st['va'] += size + 0x10000
            uc.mem_map(base, size, UC_PROT_ALL)
            st.setdefault('regions', {})[base] = size
            ret(uc, base)
        elif name == 'VirtualFree':
            addr, size, flags = arg(uc, 0), arg(uc, 1), arg(uc, 2) & 0xFFFFFFFF
            if size != 0 or flags != 0x8000 or addr not in st.get('regions', {}):
                st['unsupported'] = 'VirtualFree tham số lạ'
                ret(uc, 0)
                return
            sz = st['regions'].pop(addr)
            uc.mem_unmap(addr, sz)  # giải phóng thật: truy cập sau đó là lỗi bộ nhớ
            st.setdefault('freed', {}).setdefault(sz, []).append(addr)
            ret(uc, 1)
        elif name == 'CreateFileA':
            path = read_cstr(uc, arg(uc, 0))
            ret(uc, open_file(path, arg(uc, 1) & 0xFFFFFFFF, arg(uc, 4) & 0xFFFFFFFF))
        elif name == 'CloseHandle':
            f = st['files'].pop(arg(uc, 0), None)
            if f is not None:
                f.close()
            ret(uc, 1)
        elif name == 'GetCommandLineA':
            ret(uc, CMD_BASE)
        elif name == 'SetFilePointerEx':
            h, dist, pnew, method = arg(uc, 0), arg(uc, 1), arg(uc, 2), arg(uc, 3) & 0xFFFFFFFF
            f = st['files'].get(h)
            if f is None:
                ret(uc, 0)
                return
            try:
                f.seek(struct.unpack('<q', struct.pack('<Q', dist))[0], method)
            except (OSError, ValueError):
                ret(uc, 0)
                return
            if pnew:
                uc.mem_write(pnew, struct.pack('<Q', f.tell()))
            ret(uc, 1)

    mu.hook_add(UC_HOOK_CODE, on_stub, None, STUB, STUB + PAGE - 1)

    count = {'n': 0}

    def on_code(uc, addr, size, user):
        count['n'] += 1
        if count['n'] > max_insn:
            uc.emu_stop()

    mu.hook_add(UC_HOOK_CODE, on_code)
    # Entry: loader gọi như hàm; [rsp] là địa chỉ trả về giả.
    rsp = STACK_TOP - 0x100
    mu.mem_write(rsp, struct.pack('<Q', 0))
    mu.reg_write(UC_X86_REG_RSP, rsp)
    err = None
    try:
        mu.emu_start(image_base + entry_rva, 0, timeout=0)
    except Exception as e:
        err = str(e)
    code = st['exit']
    return {'out': bytes(out), 'exit': code, 'err': err, 'insn': count['n'],
            'unsupported': st['unsupported'], 'calls': st['calls'], 'imported': sorted(imported)}




def section_table(data):
    """Danh sách (tên, vsize, vaddr, rawsize, rawptr, characteristics) của mọi section."""
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    nsec, optsz = struct.unpack_from('<HH', data, pe + 6)[0], struct.unpack_from('<H', data, pe + 20)[0]
    sec0 = pe + 24 + optsz
    out = []
    for i in range(nsec):
        name, vsize, vaddr, rawsize, rawptr = struct.unpack_from('<8sIIII', data, sec0 + 40 * i)
        chars = struct.unpack_from('<I', data, sec0 + 40 * i + 36)[0]
        out.append((name.rstrip(b'\0').decode(), vsize, vaddr, rawsize, rawptr, chars))
    return out


def check_pe_structure(path):
    data = Path(path).read_bytes()
    assert data[:2] == b"MZ", "thiếu chữ ký MZ"
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe + 4] == b"PE\0\0", "thiếu chữ ký PE"
    machine = struct.unpack_from("<H", data, pe + 4)[0]
    assert machine == 0x8664, "không phải x64"
    assert struct.unpack_from("<H", data, pe + 24)[0] == 0x20B, "không phải PE32+"
    secs = section_table(data)
    assert {s[0] for s in secs} == {".idata", ".text", ".bss"}, "section lạ: %r" % [s[0] for s in secs]
    for name, _vs, _va, _rs, _rp, chars in secs:
        assert not (chars & 0x80000000 and chars & 0x20000000), "section RWX: " + name
    text = next(s for s in secs if s[0] == ".text")
    assert text[5] & 0x20000000 and not text[5] & 0x80000000, ".text phải RX"
    return True


def command_line(exe, prog_args):
    """Dòng lệnh kiểu Windows: tên chương trình có nháy kép, đối số chứa khoảng trắng được bọc nháy kép."""
    parts = ['"%s"' % exe]
    for a in prog_args:
        parts.append('"%s"' % a if (not a or any(c in a for c in ' \t')) else a)
    return ' '.join(parts).encode('utf-8')


def compile_win(veldanc, src, out):
    return subprocess.run([veldanc, str(src), "--native", "--target", "windows-x64", "-o", str(out)],
                          capture_output=True, text=True, timeout=120, cwd=ROOT)


def main():
    try:
        import unicorn  # noqa: F401
    except ImportError:
        print("SKIP windows: chưa cài unicorn (pip install unicorn)")
        return 0
    veldanc = os.environ.get("VELDANC")
    if not veldanc:
        print("Cần biến VELDANC trỏ tới veldanc đã biên dịch.", file=sys.stderr)
        return 2

    failures = []
    passed = 0
    with tempfile.TemporaryDirectory() as tmp:
        os.chdir(tmp)  # tệp tạm của các ca ghi/đọc nằm trong thư mục tạm
        for src in sorted(NATIVE_DIR.glob("*.veldanava")):
            exp_path = src.with_suffix(".expected")
            if not exp_path.exists() or src.stem in EMU_SKIP_STEMS:
                continue  # ca nặng (40 triệu vòng) chỉ chạy native, xem EMU_SKIP_STEMS
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            check_pe_structure(exe)
            stdin_path = src.with_suffix(".stdin")
            stdin = stdin_path.read_bytes() if stdin_path.exists() else b""
            r = run(exe, stdin)
            if r["err"] or r["unsupported"]:
                failures.append("%s: mô phỏng lỗi (%s %s)" % (src.name, r["err"], r["unsupported"]))
            elif r["out"] != exp_path.read_bytes():
                failures.append("%s: stdout khác *.expected" % src.name)
            elif r["exit"] != 0:
                failures.append("%s: mã thoát %s, cần 0" % (src.name, r["exit"]))
            else:
                passed += 1

        # FFI Windows: hàm trong bảng, stdout khớp (putchar xen revelation phải đúng thứ tự nhờ fflush).
        for src in sorted(FFI_WIN_DIR.glob("*.veldanava")) + sorted(FFI_WIN_MOCK_DIR.glob("*.veldanava")):
            exp_path = src.with_suffix(".expected")
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được: %s" % (src.name, (p.stdout + p.stderr).strip()[-200:]))
                continue
            check_pe_structure(exe)
            r = run(exe, b"")
            if r["err"] or r["unsupported"]:
                failures.append("%s: mô phỏng lỗi (%s %s)" % (src.name, r["err"], r["unsupported"]))
            elif r["out"] != exp_path.read_bytes():
                failures.append("%s: stdout khác *.expected: %r" % (src.name, r["out"][:120]))
            elif r["exit"] != 0:
                failures.append("%s: mã thoát %s, cần 0" % (src.name, r["exit"]))
            else:
                passed += 1

        # Foreign ngoài bảng FFI Windows: biên dịch phải thất bại, thông báo nêu bảng hỗ trợ.
        for src in sorted(FFI_WIN_ERR_DIR.glob("*.veldanava")):
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            msg = p.stdout + p.stderr
            if p.returncode == 0 or "chưa có trong bảng FFI của Windows" not in msg:
                failures.append("%s: cần từ chối biên dịch với thông báo bảng FFI (rc=%s)" % (src.name, p.returncode))
            else:
                passed += 1

        # Ca lỗi lúc chạy: thông báo khớp, mã thoát 1.
        for src in sorted(ERROR_DIR.glob("runtime_*.veldanava")):
            exp_path = src.with_suffix(".expected")
            if not exp_path.exists():
                continue
            exe = Path(tmp) / (src.stem + ".exe")
            p = compile_win(veldanc, src, exe)
            if p.returncode != 0:
                failures.append("%s: không biên dịch được" % src.name)
                continue
            r = run(exe, b"")
            msg = exp_path.read_text(encoding="utf-8").strip()
            if r["exit"] != 1 or msg not in r["out"].decode("utf-8", "replace"):
                failures.append("%s: cần thông báo %r và mã thoát 1 (có %r, mã %s)" % (src.name, msg, r["out"][:80], r["exit"]))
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
            want_exit = int(src.with_suffix(".exitcode").read_text().strip()) if src.with_suffix(".exitcode").exists() else 0
            r = run(exe, b"", cmdline=command_line(exe, prog_args))
            if r["err"] or r["unsupported"]:
                failures.append("%s: mô phỏng lỗi (%s %s)" % (src.name, r["err"], r["unsupported"]))
            elif r["out"] != exp_path.read_bytes() or r["exit"] != want_exit:
                failures.append("%s: stdout khác *.expected hoặc mã thoát %s, cần %s" % (src.name, r["exit"], want_exit))
            else:
                passed += 1

        # CRLF: console Windows gửi \r\n; read_line phải bỏ \r.
        rl = NATIVE_DIR / "read_line.veldanava"
        if rl.exists() and (NATIVE_DIR / "read_line.stdin").exists():
            exe = Path(tmp) / "read_line_crlf.exe"
            compile_win(veldanc, rl, exe)
            stdin = (NATIVE_DIR / "read_line.stdin").read_bytes().replace(b"\n", b"\r\n")
            r = run(exe, stdin)
            if r["out"] != (NATIVE_DIR / "read_line.expected").read_bytes() or r["exit"] != 0:
                failures.append("read_line với CRLF: kết quả khác bản LF")
            else:
                passed += 1

    for f in failures:
        print("FAIL", f)
    print("windows: ok %d, lỗi %d" % (passed, len(failures)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
