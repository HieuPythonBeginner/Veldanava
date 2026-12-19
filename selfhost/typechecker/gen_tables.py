#!/usr/bin/env python3
"""Sinh selfhost/typechecker/tc_gen.veldanava.

Gồm:
  - tc_chr(c): mã ASCII -> chuỗi một ký tự (Veldanava không có hàm đổi mã thành ký tự).
  - (sẽ bổ sung) bảng native lấy từ main.cpp và chữ ký hàm module lấy từ modules/*.veldanava.

Chạy lại khi đổi bảng: python3 selfhost/typechecker/gen_tables.py
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE / "tc_gen.veldanava"


def gen_chr() -> str:
    lines = []
    lines.append("// Mã ASCII -> chuỗi một ký tự. Sinh bởi gen_tables.py: không sửa tay.")
    lines.append("// Mã 34 (\") và 92 (\\) không có trong tên hay kiểu, nên bỏ qua (trả chuỗi rỗng).")
    lines.append("invoke tc_chr(c: origin_integer32) -> inscription:")
    for code in range(32, 127):
        if code in (34, 92):
            continue
        ch = chr(code)
        lines.append(f"    verdict c == {code}:")
        lines.append(f"        deliverance \"{ch}\";")
        lines.append("    ;")
    lines.append("    deliverance \"\";")
    lines.append(";")
    return "\n".join(lines) + "\n"


def main():
    OUT.write_text("\n".join([gen_chr()]), encoding="utf-8")
    print("wrote", OUT)


if __name__ == "__main__":
    main()
