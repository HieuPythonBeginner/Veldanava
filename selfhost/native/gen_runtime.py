#!/usr/bin/env python3
"""Sinh selfhost/native/cg_rt.veldanava từ phần runtime của native_codegen.cpp.

Phần runtime (các emit_* trong class Gen) là chuỗi lệnh `bytes({...});` cùng vài lời gọi
Asm (bind, new_label, jcc, jmp, call, imm32, rip_bss) và die_with. Bộ sinh này dịch từng dòng
theo mẫu cố định, giữ nguyên thứ tự byte và chú thích, nên kết quả khớp C++ từng byte.
Mọi dòng không khớp mẫu nào đều làm bộ sinh báo lỗi (không đoán).

Cách dùng (từ gốc repo):  python3 selfhost/native/gen_runtime.py
"""
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
CPP = HERE.parent.parent / "Veldanava" / "compiler" / "src" / "backend" / "native" / "native_codegen.cpp"
OUT = HERE / "cg_rt.veldanava"

# Thứ tự phát runtime, đúng theo Gen::run() (native_codegen.cpp).
RUNTIME_ORDER = ["print_int", "print_uint", "raw_alloc", "raw_free", "die", "str_concat",
                 "int_to_str", "char_from", "str_index", "cstr", "pack", "write_all", "read_line"]
# Nhãn runtime: theo đúng thứ tự cấp nhãn trong Gen::run() (C++).
LABELS = ["print_int", "print_int_err", "print_uint", "raw_alloc", "raw_free", "die", "str_concat",
          "int_to_str", "char_from", "str_index", "cstr", "pack", "write_all", "read_line"]


# Ô BSS của runtime Linux: cấp ngay sau kHeapHead (0), theo đúng thứ tự trong Gen::run().
LINUX_BSS = ["linux_heap_ptr", "linux_heap_end", "linux_hdr_ptr", "linux_hdr_base", "linux_hdr_end",
             "linux_free_head", "linux_hfree_head"]


def bss_const(name: str) -> str:
    """Tên hằng cg_core cho ô BSS: kHeapHead -> CG_HEAP_HEAD, linux_x -> CG_LINUX_X."""
    if name == "kHeapHead":
        return "CG_HEAP_HEAD"
    if name in LINUX_BSS:
        return "CG_" + name.upper()
    if name.startswith("win_") and name[4:] in WIN_BSS:
        return "cw_" + name[4:]  # khai báo trong cg_win.veldanava (cw_hdr_base = 16, ...)
    raise ValueError("ô BSS không biết: " + name)


def dec(tok: str) -> str:
    """Đổi literal hex C++ sang thập phân (Veldanava không có hex)."""
    tok = tok.strip()
    if re.fullmatch(r"-?0[xX][0-9A-Fa-f]+", tok):
        neg = tok.startswith("-")
        v = int(tok.lstrip("-"), 16)
        return str(-v if neg else v)
    if re.fullmatch(r"-?\d+", tok):
        return tok
    raise ValueError("literal không hỗ trợ: " + tok)


# Số hiệu Sys của Linux (native_codegen.cpp: enum class Sys).
SYS_NR = {"Read": 0, "Write": 1, "Open": 2, "Close": 3, "Lseek": 8, "Mmap": 9, "Munmap": 11, "Madvise": 28, "Exit": 60}
# Routine chỉ dành cho đích khác (bare-metal, Windows): không sinh vào cg_rt của ELF Linux.
ROUTINES_SKIPPED = {"bare_io", "win_io", "win_argv"}
# Ô BSS của runtime Windows (C++: win_hdr_base_ ... win_hfree_head_), đặt trong cg_win_bss.
WIN_BSS = ["hdr_base", "hdr_ptr", "hdr_end", "data_ptr", "data_end", "free_head", "hfree_head"]
# Routine có nhánh Windows riêng (raw_alloc, raw_free: heap; read_line: bỏ CR): sinh cả hai bản, chọn theo cg_win.
DISPATCHED = {"raw_alloc", "raw_free", "read_line"}


def select_linux(lines):
    return select_target(lines, "LinuxX64")


def select_target(lines, target):
    """Chọn nhánh theo đích `target` (LinuxX64 hoặc WindowsX64) trong các khối `if (target_ == Target::X) {...}`.

    Nhánh có điều kiện đúng `target` nếu có; không thì nhánh `else`; không có thì bỏ khối. Câu lệnh đơn
    `if (target_ == X) stmt;` chỉ giữ lại khi X == target. Đệ quy cho khối lồng nhau.
    """
    out = []
    i = 0
    while i < len(lines):
        raw = lines[i]
        # Dòng điều kiện có thể kèm chú thích cuối dòng: so khớp phần mã, giữ nguyên dòng gốc khi không chọn.
        code_of = lambda t: re.sub(r"\s*//.*$", "", t)
        m = re.fullmatch(r"(\s*)if \(target_ == Target::(\w+)\) \{", code_of(raw))
        if m:
            ind = m.group(1)
            branches = [(m.group(2), [])]  # (đích điều kiện | None cho else, nội dung)
            j = i + 1
            while True:
                if j >= len(lines):
                    raise ValueError("khối if đích không đóng: " + raw)
                l = lines[j]
                lc = code_of(l)
                mm = re.fullmatch(re.escape(ind) + r"\} else if \(target_ == Target::(\w+)\) \{", lc)
                if mm:
                    branches.append((mm.group(1), []))
                elif lc == ind + "} else {":
                    branches.append((None, []))
                elif lc == ind + "}":
                    break
                else:
                    branches[-1][1].append(l)
                j += 1
            # Nhánh đúng: nhánh có điều kiện == target nếu có, không thì nhánh else.
            match = [b for cond, b in branches if cond == target]
            chosen = match or [b for cond, b in branches if cond is None]
            if chosen:
                out.extend(select_target(chosen[0], target))
            i = j + 1
            continue
        m1 = re.fullmatch(r"(\s*)if \(target_ == Target::(\w+)\) (.*;)\s*", raw)
        if m1:
            if m1.group(2) == target:
                out.append(m1.group(1) + m1.group(3))
            i += 1
            continue
        out.append(raw)
        i += 1
    return out


def split_comment(line: str):
    i = line.find("//")
    if i < 0:
        return line.rstrip(), ""
    return line[:i].rstrip(), line[i:].rstrip()


def translate_bytes(args: str) -> str:
    items = [dec(x) for x in args.split(",") if x.strip()]
    return " ".join(f"cg_b(m, {v});" for v in items)


def translate_stmt(code: str) -> str:
    """Dịch một câu lệnh C++ (không có comment) sang Veldanava. Trả về chuỗi có thể rỗng."""
    c = code.strip()
    if c == "":
        return ""
    m = re.fullmatch(r"bytes\(\{(.*)\}\);", c)
    if m:
        return translate_bytes(m.group(1))
    m = re.fullmatch(r"a_\.bind\((\w+)\);", c)
    if m:
        return f"cg_bind(m, {m.group(1)});"
    m = re.fullmatch(r"a_\.jmp\((\w+)\);", c)
    if m:
        return f"cg_jmp(m, {m.group(1)});"
    m = re.fullmatch(r"a_\.call\((\w+)\);", c)
    if m:
        return f"cg_call(m, {m.group(1)});"
    m = re.fullmatch(r"a_\.jcc\(([^,]+),\s*(\w+)\);", c)
    if m:
        return f"cg_jcc(m, {dec(m.group(1))}, {m.group(2)});"
    m = re.fullmatch(r"a_\.imm32\((-?\w+)\);", c)
    if m:
        return f"cg_imm32(m, {dec(m.group(1))});"
    m = re.fullmatch(r"a_\.rip_bss\(\{(.*)\},\s*(?:static_cast<std::size_t>\((\w+)\)|(kHeapHead))\);", c)
    if m:
        pre = translate_bytes(m.group(1))
        slot = m.group(3) or m.group(2).rstrip("_")
        return pre + f" cg_bss_ref(m, {bss_const(slot)});"
    # imm64(v): 8 byte little-endian (C++ Gen::imm64)
    m = re.fullmatch(r"imm64\((.*)\);", c)
    if m:
        v = int(dec(m.group(1)))
        if not 0 <= v < 2 ** 64:
            raise ValueError("imm64 ngoài dải u64: " + c)
        lo, hi = v & 0xFFFFFFFF, v >> 32
        # cg_imm32 nhận i32: đổi nửa thấp >= 2^31 sang số âm (byte thấp như nhau nhờ & 255)
        lo = lo - 2 ** 32 if lo >= 2 ** 31 else lo
        hi = hi - 2 ** 32 if hi >= 2 ** 31 else hi
        return f"cg_imm64(m, {lo}, {hi});"
    m = re.fullmatch(r"die_with\(\"(.*)\"\);", c)
    if m:
        return f"cg_die_with(m, \"{m.group(1)}\");"
    if c == "test_rax();":
        return "cg_test_rax(m);"
    # fflush trước khi thoát: C++ chỉ sinh byte khi có FFI (ffi_); selfhost chưa có FFI nên là no-op.
    if c == "emit_exit_flush();":
        return "cg_exit_flush(m);"
    m = re.fullmatch(r"int (\w+) = a_\.new_label\(\);", c)
    if m:
        return f"establish origin_integer32 {m.group(1)} = cg_new_label(m);"
    m = re.fullmatch(r"int (.+);", c)
    if m:
        # int a = a_.new_label(), b = a_.new_label(), ...;
        parts = []
        for piece in m.group(1).split(","):
            mm = re.fullmatch(r"\s*(\w+) = a_\.new_label\(\)\s*", piece)
            if not mm:
                raise ValueError("khai báo int không hỗ trợ: " + c)
            parts.append(f"establish origin_integer32 {mm.group(1)} = cg_new_label(m);")
        return " ".join(parts)
    # Gọi hệ thống Linux (C++: sys_nr/sys_insn với Sys::Write = 1): mov eax, 1; syscall.
    m = re.fullmatch(r"sys_nr\(Sys::(\w+)\);", c)
    if m and m.group(1) in SYS_NR:
        if m.group(1) == "Read":  # Gen: Sys::Read -> xor eax, eax (31 C0)
            return "cg_b(m, 49); cg_b(m, 192);"
        return f"cg_b(m, 184); cg_imm32(m, {SYS_NR[m.group(1)]});"
    m = re.fullmatch(r"sys_insn\(Sys::(\w+)\);", c)
    if m and m.group(1) in SYS_NR:
        # Linux: 0F 05; Windows: lời gọi routine (cg_win.veldanava). Chọn theo cg_win lúc sinh mã.
        return f"cg_sys_insn(m, {SYS_NR[m.group(1)]});"
    raise ValueError("câu lệnh không khớp mẫu: " + c)


_INL_HEAD = re.compile(r"^    void (inl_\w+|imm64)\((.*)\) \{$")
_INL_CALL = re.compile(r"^(\s*)(inl_\w+)\((.*)\);(\s*//.*)?$")
_LOCAL = re.compile(r"\bint (\w+) = a_\.new_label\(\);")
_inl_counter = [0]


def take_inline_defs(body):
    """Tách các định nghĩa helper (inl_*, imm64) khỏi thân runtime. Trả về (còn lại, {tên: (tham số, dòng thân)})."""
    rest, defs = [], {}
    i = 0
    while i < len(body):
        m = _INL_HEAD.match(body[i])
        if m:
            name = m.group(1)
            params = [x.strip().split()[-1] for x in m.group(2).split(",") if x.strip()]
            j = i + 1
            inner = []
            while body[j] != "    }":
                inner.append(body[j])
                j += 1
            defs[name] = (params, inner)
            i = j + 1
            continue
        rest.append(body[i])
        i += 1
    return rest, defs


def expand_inline(lines, defs, depth=0):
    """Thay mỗi lời gọi inl_X(args); bằng thân của X: thế tham số và đổi tên biến cục bộ (tránh trùng)."""
    if depth > 8:
        raise ValueError("inline lồng quá sâu")
    out = []
    for raw in lines:
        m = _INL_CALL.match(raw)
        if not m:
            out.append(raw)
            continue
        ind, name, argstr, cmt = m.group(1), m.group(2), m.group(3), m.group(4) or ""
        if name not in defs:
            raise ValueError("inline không có định nghĩa: " + name)
        params, inner = defs[name]
        args = [a.strip() for a in argstr.split(",") if a.strip()]
        if len(args) != len(params):
            raise ValueError("sai số đối số cho " + name)
        _inl_counter[0] += 1
        k = _inl_counter[0]
        locals_ = set(_LOCAL.findall("\n".join(inner)))
        body = []
        for line in inner:
            t = line
            for pname, arg in zip(params, args):
                t = re.sub(r"\b" + re.escape(pname) + r"\b", arg, t)
            for lname in locals_:
                t = re.sub(r"\b" + re.escape(lname) + r"\b", f"{lname}_i{k}", t)
            body.append(t)
        out.extend(expand_inline([ind + x[4:] if x.startswith("        ") else x for x in body], defs, depth + 1))
    return out


# Hàm thành viên C++ dùng trong nhánh Windows của heap: khai triển tại chỗ (không có hàm trong Veldanava).
HELPER_NAMES = ["pool_fit_scan", "pool_coalesce", "emit_gen_bump", "emit_gen_match", "emit_tag_rdx", "emit_hdr_mask"]
OUT_WIN = HERE / "cg_rt_win.veldanava"
_MEMBER_HEAD = re.compile(r"^    void (\w+)\((.*)\) \{$")
_HELPER_CALL = re.compile(r"^(\s*)(" + "|".join(HELPER_NAMES) + r")\((.*)\);\s*(//.*)?$")
_TERNARY_U8 = re.compile(r"static_cast<std::uint8_t>\((\w+) \? (0x[0-9A-Fa-f]+) : (0x[0-9A-Fa-f]+)\)")
_CAST_U8 = re.compile(r"static_cast<std::uint8_t>\((0x[0-9A-Fa-f]+)\)")
_member_counter = [0]


def collect_helpers(lines):
    """Lấy thân các hàm thành viên trong HELPER_NAMES (tên -> (tham số, dòng thân)) từ toàn bộ lớp Gen."""
    helpers = {}
    i = 0
    while i < len(lines):
        m = _MEMBER_HEAD.match(lines[i])
        if m and m.group(1) in HELPER_NAMES:
            params = [x.strip().split()[-1] for x in m.group(2).split(",") if x.strip()]
            j = i + 1
            inner = []
            while lines[j] != "    }":
                inner.append(lines[j])
                j += 1
            helpers[m.group(1)] = (params, inner)
            i = j + 1
            continue
        i += 1
    missing = set(HELPER_NAMES) - set(helpers)
    if missing:
        raise ValueError("không tìm thấy hàm thành viên: " + ", ".join(sorted(missing)))
    return helpers


def expand_members(lines, helpers, depth=0):
    """Thay mỗi lời gọi hàm thành viên bằng thân của nó: thế tham số, đổi tên nhãn cục bộ (duy nhất theo lần gọi),
    chọn nhánh `if (tham_số_bool)` / ternary theo đối số literal true/false."""
    if depth > 8:
        raise ValueError("hàm thành viên lồng quá sâu")
    out = []
    for raw in lines:
        m = _HELPER_CALL.match(raw)
        if not m:
            out.append(raw)
            continue
        ind, name, argstr = m.group(1), m.group(2), m.group(3)
        params, inner = helpers[name]
        args = [a.strip() for a in argstr.split(",") if a.strip()]
        if len(args) != len(params):
            raise ValueError("sai số đối số cho " + name + ": " + raw)
        _member_counter[0] += 1
        k = _member_counter[0]
        subs = dict(zip(params, args))
        locals_ = set(re.findall(r"(\w+) = a_\.new_label\(\)", "\n".join(inner)))

        def subst(text):
            for p_, a_ in subs.items():
                text = re.sub(r"\b" + re.escape(p_) + r"\b", a_, text)
            for l_ in locals_:
                text = re.sub(r"\b" + re.escape(l_) + r"\b", f"{l_}_m{k}", text)
            return text

        body = []
        last = None  # kết quả `if (bool)` gần nhất, chờ nhánh else

        def emit(code, cmt):
            if code:
                code = subst(code)
            if code and cmt:
                body.append(ind + code + "  " + cmt)
            elif code:
                body.append(ind + code)
            elif cmt:
                body.append(ind + cmt)

        for line in inner:
            code, cmt = split_comment(line.strip())
            def pick(t):
                v = subs.get(t.group(1))
                if v not in ("true", "false"):
                    raise ValueError("ternary không phải tham số bool: " + line)
                return t.group(2) if v == "true" else t.group(3)
            code = _TERNARY_U8.sub(pick, code)
            code = _CAST_U8.sub(r"\1", code)
            mi = re.fullmatch(r"if \((\w+)\) (.*)", code)
            if mi and subs.get(mi.group(1)) in ("true", "false"):
                last = subs[mi.group(1)] == "true"
                if last:
                    emit(mi.group(2), cmt)
                continue
            me = re.fullmatch(r"else (.*)", code)
            if me:
                if last is None:
                    raise ValueError("else không có if trong " + name)
                if not last:
                    emit(me.group(1), cmt)
                last = None
                continue
            if re.match(r"if \(", code):
                raise ValueError("if không khai triển được trong " + name + ": " + line)
            emit(code, cmt)
        out.extend(expand_members(body, helpers, depth + 1))
    return out


_HEAD_WIN = [
    "// Heap của runtime Windows (raw_alloc, raw_free), sinh tự động từ native_codegen.cpp bằng",
    "// selfhost/native/gen_runtime.py (nhánh WindowsX64 của emit_raw_alloc/emit_raw_free; các hàm thành viên",
    "// pool_fit_scan, pool_coalesce, emit_gen_bump/match, emit_tag_rdx, emit_hdr_mask được khai triển tại chỗ).",
    "// KHÔNG sửa tay: sửa bộ sinh rồi chạy lại. Dùng các ô BSS cw_* (cg_win_bss) nên được ghép sau cg_win.veldanava.",
    "",
]


def emit_routines(body, target):
    """Dịch các hàm emit_* trong thân runtime sang Veldanava cho đích `target` ('linux' hoặc 'win').

    Đích 'win' chỉ phát các routine trong DISPATCHED (heap); đích 'linux' phát mọi routine và đổi tên
    routine heap thành *_linux (dispatcher trong cg_runtime_emit chọn theo cg_win lúc chạy).
    """
    out = []
    i = 0
    cur_fn = None
    pending = []  # chú thích cấp đầu chờ hàm kế tiếp; bị bỏ nếu hàm đó không được sinh
    while i < len(body):
        raw = body[i]
        s = raw.strip()
        if s.startswith("void emit_") and s.endswith("() {"):
            name = s[len("void emit_"):-len("() {")]
            if name in ROUTINES_SKIPPED or (target == "win" and name not in DISPATCHED):
                cur_fn = "__skip__"
                pending = []
                i += 1
                continue
            out.extend(pending)
            pending = []
            fname = name + ("_linux" if target == "linux" else "_win") if name in DISPATCHED else name
            out.append(f"Omniversal_Providence invoke cg_emit_{fname}(m: spatial_link_core_to origin_integer32):")
            cur_fn = name
            i += 1
            continue
        if raw == "    }":
            if cur_fn != "__skip__":
                out.append(";")
                out.append("")
            cur_fn = None
            i += 1
            continue
        if cur_fn == "__skip__":
            i += 1
            continue
        if cur_fn is None and raw.startswith("    ") and not raw.startswith("     ") and s.endswith("{") \
                and re.match(r"\w[\w:<>\* ]*\s+\w+\(.*\) \{$", s):
            # Hàm trợ giúp khác của đích (ví dụ win_prologue): không thuộc runtime ELF Linux, bỏ qua.
            cur_fn = "__skip__"
            pending = []
            i += 1
            continue
        if cur_fn is None:
            if s == "":
                i += 1
                continue
            if s.startswith("//"):
                pending.append(s)
                i += 1
                continue
            raise ValueError("dòng ngoài hàm: " + raw)
        if s == "":
            out.append("")
            i += 1
            continue
        if s.startswith("//"):
            out.append("    " + s)
            i += 1
            continue
        code, comment = split_comment(s)
        # câu lệnh có thể có nhiều phần, nhưng mỗi dòng C++ trong runtime là một câu lệnh
        translated = re.sub(r"\bL_(\w+?)_\b", r"L_\1", translate_stmt(code))
        if comment:
            out.append("    " + translated + " " + comment)
        else:
            out.append("    " + translated)
        i += 1
    return out


def main() -> None:
    lines = CPP.read_text(encoding="utf-8").split("\n")
    # Tìm đúng các hàm emit_* trong vùng runtime.
    start = next(i for i, l in enumerate(lines) if l.strip() == "// ------------------------------------------------------- runtime ----")
    end = next(i for i in range(start, len(lines)) if lines[i].startswith("};"))
    body0, inl_defs = take_inline_defs(lines[start + 1:end])
    helpers = collect_helpers(lines)
    linux_body = expand_members(expand_inline(select_target(body0, "LinuxX64"), inl_defs), helpers)
    win_body = expand_members(expand_inline(select_target(body0, "WindowsX64"), inl_defs), helpers)

    out = []
    out.append("// Các routine runtime, sinh tự động từ native_codegen.cpp (phần emit_*) bằng")
    out.append("// selfhost/native/gen_runtime.py. KHÔNG sửa tay: sửa bộ sinh rồi chạy lại.")
    out.append("//")
    out.append("// Cần tệp cg_layout.veldanava, cg_asm.veldanava và tc_text.veldanava (tx_*) được ghép trước.")
    out.append("// Nhánh Windows của routine heap nằm trong cg_rt_win.veldanava (ghép sau cg_win.veldanava).")
    out.append("")
    out.append("establish origin_integer32 CG_HEAP_HEAD = 0;")
    for idx, name in enumerate(LINUX_BSS):
        out.append(f"establish origin_integer32 CG_{name.upper()} = {8 + 8 * idx};")
    for name in LABELS:
        out.append(f"establish origin_integer32 L_{name} = 0;")
    out.append("")
    out.append("// ID văn bản của đúng một ký tự xuống dòng (mã 10). tc_chr không trả về ký tự điều khiển,")
    out.append("// nên ghi mã trực tiếp vào arena rồi intern.")
    out.append("Omniversal_Providence invoke cg_newline_text(m: spatial_link_core_to origin_integer32) -> origin_integer32:")
    out.append("    establish origin_integer32 st = tx_top;")
    out.append("    tx_put(m, 10);")
    out.append("    deliverance tx_intern_top(m, st);")
    out.append(";")
    out.append("")
    out.append("// Thông báo lỗi runtime: ghi msg + xuống dòng ra stderr rồi thoát (C++: die_with).")
    out.append("Omniversal_Providence invoke cg_die_with(m: spatial_link_core_to origin_integer32, msg: inscription):")
    out.append("    establish origin_integer32 full = tx_cat(m, tx_lit(m, msg), cg_newline_text(m));")
    out.append("    cg_lea_rsi_data(m, cg_data_string(m, full));")
    out.append("    cg_b(m, 186);")
    out.append("    cg_imm32(m, tx_slen(m, full));")
    out.append("    cg_jmp(m, L_die);")
    out.append(";")
    out.append("")
    out.append("// test rax, rax (C++: test_rax).")
    out.append("Omniversal_Providence invoke cg_test_rax(m: spatial_link_core_to origin_integer32):")
    out.append("    cg_b(m, 72); cg_b(m, 133); cg_b(m, 192);")
    out.append(";")
    out.append("")
    out.append("// Cấp các nhãn runtime theo đúng thứ tự Gen::run(), rồi phát các routine theo thứ tự đó.")
    # Tách hai pha như C++ Gen::run(): nhãn cấp TRƯỚC hàm người dùng, còn routine phát SAU hàm người dùng.
    out.append("Omniversal_Providence invoke cg_runtime_labels(m: spatial_link_core_to origin_integer32):")
    for name in LABELS:
        out.append(f"    L_{name} = cg_new_label(m);")
    out.append(";")
    out.append("")
    out.append("Omniversal_Providence invoke cg_runtime_emit(m: spatial_link_core_to origin_integer32):")
    for name in RUNTIME_ORDER:
        if name in DISPATCHED:
            # Heap: chọn nhánh theo đích lúc chạy bộ sinh mã (cg_win do cg_main đặt).
            out.append("    verdict cg_win == 1:")
            out.append(f"        cg_emit_{name}_win(m);")
            out.append("    ;")
            out.append("    verdict cg_win == 0:")
            out.append(f"        cg_emit_{name}_linux(m);")
            out.append("    ;")
        else:
            out.append(f"    cg_emit_{name}(m);")
    out.append(";")
    out.append("")
    out.extend(emit_routines(linux_body, "linux"))

    OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"wrote {OUT} ({len(out)} dòng)")

    win = list(_HEAD_WIN) + emit_routines(win_body, "win")
    OUT_WIN.write_text("\n".join(win) + "\n", encoding="utf-8")
    print(f"wrote {OUT_WIN} ({len(win)} dòng)")


if __name__ == "__main__":
    main()
