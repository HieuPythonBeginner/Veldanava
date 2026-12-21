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
                 "int_to_str", "str_index", "cstr", "pack", "write_all", "read_line"]
# Nhãn runtime: chỉ số 0..10 theo đúng thứ tự cấp nhãn trong Gen::run().
LABELS = ["print_int", "print_uint", "raw_alloc", "raw_free", "die", "str_concat",
          "int_to_str", "str_index", "cstr", "pack", "write_all", "read_line"]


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
    m = re.fullmatch(r"a_\.rip_bss\(\{(.*)\},\s*kHeapHead\);", c)
    if m:
        pre = translate_bytes(m.group(1))
        return pre + " cg_bss_ref(m, CG_HEAP_HEAD);"
    m = re.fullmatch(r"die_with\(\"(.*)\"\);", c)
    if m:
        return f"cg_die_with(m, \"{m.group(1)}\");"
    if c == "test_rax();":
        return "cg_test_rax(m);"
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
    if c == "sys_nr(Sys::Write);":
        return "cg_b(m, 184); cg_imm32(m, 1);"
    if c == "sys_insn(Sys::Write);":
        return "cg_b(m, 15); cg_b(m, 5);"
    raise ValueError("câu lệnh không khớp mẫu: " + c)


def main() -> None:
    lines = CPP.read_text(encoding="utf-8").split("\n")
    # Tìm đúng các hàm emit_* trong vùng runtime.
    start = next(i for i, l in enumerate(lines) if l.strip() == "// ------------------------------------------------------- runtime ----")
    end = next(i for i in range(start, len(lines)) if lines[i].startswith("};"))
    body = lines[start + 1:end]

    out = []
    out.append("// Các routine runtime, sinh tự động từ native_codegen.cpp (phần emit_*) bằng")
    out.append("// selfhost/native/gen_runtime.py. KHÔNG sửa tay: sửa bộ sinh rồi chạy lại.")
    out.append("//")
    out.append("// Cần tệp cg_layout.veldanava, cg_asm.veldanava và tc_text.veldanava (tx_*) được ghép trước.")
    out.append("")
    out.append("establish origin_integer32 CG_HEAP_HEAD = 0;")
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
    out.append("// Cấp 11 nhãn runtime theo đúng thứ tự Gen::run(), rồi phát các routine theo thứ tự đó.")
    out.append("Omniversal_Providence invoke cg_runtime(m: spatial_link_core_to origin_integer32):")
    for name in LABELS:
        out.append(f"    L_{name} = cg_new_label(m);")
    for name in RUNTIME_ORDER:
        out.append(f"    cg_emit_{name}(m);")
    out.append(";")
    out.append("")

    i = 0
    cur_fn = None
    while i < len(body):
        raw = body[i]
        s = raw.strip()
        if s.startswith("void emit_") and s.endswith("() {"):
            name = s[len("void emit_"):-len("() {")]
            out.append(f"Omniversal_Providence invoke cg_emit_{name}(m: spatial_link_core_to origin_integer32):")
            cur_fn = name
            i += 1
            continue
        if raw == "    }":
            out.append(";")
            out.append("")
            cur_fn = None
            i += 1
            continue
        if cur_fn is None:
            if s == "" :
                i += 1
                continue
            if s.startswith("//"):
                out.append(s)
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

    # Viết hàm tổng hợp cho runtime đã gọi trong cg_runtime (dựng sẵn ở trên).
    OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"wrote {OUT} ({len(out)} dòng)")


if __name__ == "__main__":
    main()
