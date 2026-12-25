#!/usr/bin/env python3
"""Sinh selfhost/typechecker/tc_gen.veldanava.

Gồm:
  - tc_chr(c): mã ASCII -> chuỗi một ký tự (Veldanava không có hàm đổi mã thành ký tự).
  - (sẽ bổ sung) bảng native lấy từ main.cpp và chữ ký hàm module lấy từ modules/*.veldanava.

Chạy lại khi đổi bảng: python3 selfhost/typechecker/gen_tables.py
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent

HERE = Path(__file__).resolve().parent
OUT = HERE / "tc_gen.veldanava"


def gen_chr() -> str:
    lines = []
    lines.append("// Mã ASCII -> chuỗi một ký tự. Sinh bởi gen_tables.py: không sửa tay.")
    lines.append("// Mã ngoài bảng (gồm 34, 92 và byte không ASCII) do chain<->rune_from tạo: đúng một byte như C++.")
    lines.append("Omniversal_Providence invoke tc_chr(c: origin_integer32) -> inscription:")
    # Mã 10 (dòng mới): chuỗi chứa ký tự xuống dòng thật (lexer chấp nhận; không có escape \n).
    lines.append("    verdict c == 10:")
    lines.append("        deliverance \"" + "\n" + "\";")
    lines.append("    ;")
    for code in range(32, 127):
        if code in (34, 92):
            continue
        ch = chr(code)
        lines.append(f"    verdict c == {code}:")
        lines.append(f"        deliverance \"{ch}\";")
        lines.append("    ;")
    lines.append("    deliverance chain<->rune_from(c);")
    lines.append(";")
    return "\n".join(lines) + "\n"


NAT_RE = re.compile(
    r'register_native_function\("([^"]+)",\s*"([^"]*)",\s*(-?\d+)'
    r'(?:,\s*(true|false))?(?:,\s*(true|false))?(?:,\s*\{([^}]*)\})?\)')


def lit(s: str) -> str:
    assert '"' not in s and "\\" not in s, s
    return f'tx_lit(m, "{s}")'


def canon(t: str) -> str:
    """Kiểu nguồn -> văn bản canonical (T[] -> array[T]). Chỉ các dạng gặp trong modules/."""
    t = t.strip()
    while t.endswith("[]"):
        t = "array[" + t[:-2] + "]"
    return t


def gen_natives() -> str:
    src = (ROOT / "Veldanava/compiler/src/main.cpp").read_text(encoding="utf-8")
    out = ["// Bảng native (g_native_registry). Sinh từ main.cpp bởi gen_tables.py: không sửa tay.",
           "Omniversal_Providence invoke tc_init_natives(m: spatial_link_core_to origin_integer32):"]
    count = 0
    for mo in NAT_RE.finditer(src):
        name, ret, minargs, var, anyarg, params = mo.groups()
        var = "1" if var == "true" else "0"
        anyarg = "1" if anyarg == "true" else "0"
        out.append(f"    tc_nat_begin(m, {lit(name)}, {lit(ret)}, {minargs}, {var}, {anyarg});")
        for pt in re.findall(r'"([^"]*)"', params or ""):
            out.append(f"    tc_nat_param(m, {lit(pt)});")
        count += 1
    out.append(";")
    out.append(f"// {count} native.")
    return "\n".join(out) + "\n"


FUNC_RE = re.compile(r"^(\s*)(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance)\s+)?(proclaim\s+)?invoke\s+(\w+)\((.*?)\)\s*(?:->\s*(\S.*?))?\s*:\s*$")
REALM_RE = re.compile(r"^realm\s+(\w+)\s*:\s*$")


def parse_params(text: str):
    params = []
    depth, cur = 0, ""
    for ch in text + ",":
        if ch == "," and depth == 0:
            if cur.strip():
                name, _, typ = cur.partition(":")
                params.append(canon(typ))
            cur = ""
            continue
        if ch in "([<":
            depth += 1
        elif ch in ")]>":
            depth -= 1
        cur += ch
    return params


def module_functions(path: Path):
    """(qualified, name, params, ret) theo ModuleLoader: hàm top-level -> module<->tên;
    hàm proclaim trong realm -> realm<->tên."""
    mod = path.stem
    funcs = []
    realm = None
    for line in path.read_text(encoding="utf-8").splitlines():
        if line and not line[0].isspace():
            rm = REALM_RE.match(line)
            realm = rm.group(1) if rm else None
            if not rm and line.startswith("Omniversal_Providence invoke "):
                pass
        m_ = FUNC_RE.match(line)
        if not m_:
            continue
        indent, proclaim, name, params, ret = m_.groups()
        if indent == "" and not proclaim:
            qual = f"{mod}<->{name}"
        elif realm is not None and indent != "" and proclaim:
            qual = f"{realm}<->{name}"
        else:
            continue
        funcs.append((qual, name, parse_params(params), canon(ret) if ret else "origin_integer32"))
    return mod, funcs


def gen_modules() -> str:
    out = ["// Chữ ký hàm module (ModuleLoader). Sinh từ modules/*.veldanava bởi gen_tables.py: không sửa tay.",
           "Omniversal_Providence invoke tc_init_modules(m: spatial_link_core_to origin_integer32):"]
    total = 0
    for path in sorted((ROOT / "modules").glob("*.veldanava")):
        mod, funcs = module_functions(path)
        for qual, name, params, ret in funcs:
            out.append(f"    tc_mod_begin(m, {lit(mod)}, {lit(qual)}, {lit(name)}, {lit(ret)});")
            for pt in params:
                out.append(f"    tc_mod_param(m, {lit(pt)});")
            total += 1
    out.append(";")
    out.append(f"// {total} hàm.")
    return "\n".join(out) + "\n"


def main():
    body = "\n".join([gen_chr(), gen_natives(), gen_modules()])
    OUT.write_text(body, encoding="utf-8")
    print("wrote", OUT)


if __name__ == "__main__":
    main()
