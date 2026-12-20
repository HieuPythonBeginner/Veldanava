#!/usr/bin/env python3
"""Dry-run: báo cáo các thay đổi cấp phép theo docs/design/licensing.md. KHÔNG ghi tệp nào.

Quy tắc đề xuất:
  - biến (establish/immutable/vessel_of_creation): Sanction: phải có loại đó.
  - invoke/genus/composaggregate khai báo trong tệp: Sanction: phải có Sanc_<loại> <tên>();
    (bắt buộc dạng có ngoặc; dạng cũ 'Sanc_<loại> <tên>;' được đề xuất đổi thành 'Sanc_<loại> <tên>();';
     'tên();' đứng riêng không cấp phép cho hàm/class/struct do người dùng viết)
  - từ khóa cần Genesis: không tiền tố 'genesis' và không có trong Genesis: -> thêm vào Genesis:
    (dùng tiền tố 'genesis' là việc cần quyết định, chỉ đếm).
"""
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else "."
VAR_KINDS = ["establish", "immutable", "vessel_of_creation"]
DECL_KINDS = {"invoke": "Sanc_invoke", "genus": "Sanc_genus", "composaggregate": "Sanc_composaggregate"}
NEED_GENESIS = {"verdict", "endure", "traverse", "fate", "recognition", "establish", "immutable",
                "vessel_of_creation", "invoke", "genus", "composaggregate"}
EXEMPT = {"main"}

STR_RE = re.compile(r'"(?:\\.|[^"\\\n])*"')


def strip_code(text):
    """Bỏ chuỗi và chú thích // để tránh khớp nhầm."""
    out_lines = []
    for line in text.split("\n"):
        line = STR_RE.sub('""', line)
        idx = line.find("//")
        if idx >= 0:
            line = line[:idx]
        out_lines.append(line)
    return out_lines


def find_blocks(lines, header):
    """Trả về danh sách (chỉ số dòng tiêu đề, chỉ số dòng đóng ';')."""
    blocks = []
    hre = re.compile(r"^(\s*)" + header + r"\s*$")
    for i, raw in enumerate(lines):
        m = hre.match(raw)
        if not m:
            continue
        indent = m.group(1)
        close = None
        for j in range(i + 1, len(lines)):
            s = lines[j]
            if re.match(r"^" + indent + r";\s*$", s):
                close = j
                break
        if close is not None:
            blocks.append((i, close, indent))
    return blocks


def block_entries(lines, blk):
    i, close, _ = blk
    return [lines[k].strip() for k in range(i + 1, close) if lines[k].strip()]


def analyze(path):
    with open(path, encoding="utf-8") as f:
        text = f.read()
    raw = text.split("\n")
    code = strip_code(text)
    body = "\n".join(code)
    result = {"path": path, "add_sanction": [], "replace_sanction": [], "add_genesis": [],
              "no_sanction_block": False, "no_genesis_block": False, "prefix_uses": 0}

    sblocks = find_blocks(raw, "Sanction:")
    gblocks = find_blocks(raw, "Genesis:")
    s_entries = set()
    for b in sblocks:
        s_entries.update(block_entries(raw, b))
    g_entries = set()
    for b in gblocks:
        g_entries.update(block_entries(raw, b))

    # Biến: loại biến đang dùng
    for kind in VAR_KINDS:
        if re.search(r"\b" + kind + r"\s+[A-Za-z_(]", body) and not any(e.rstrip(";") == kind for e in s_entries):
            result["add_sanction"].append(kind + ";")

    # Hàm/class/struct khai báo trong tệp
    for kw, sanc in DECL_KINDS.items():
        for m in re.finditer(r"\b" + kw + r"\s+([A-Za-z_]\w*)", body):
            name = m.group(1)
            if name in EXEMPT:
                continue
            want = sanc + " " + name + "();"
            if any(e == want for e in s_entries):
                continue
            old = sanc + " " + name + ";"
            if any(e == old for e in s_entries):
                result["replace_sanction"].append((old, want))
            else:
                result["add_sanction"].append(want)

    # Từ khóa cần Genesis
    for kw in sorted(NEED_GENESIS):
        for m in re.finditer(r"(\bgenesis\s+)?\b" + kw + r"\b(?=\s+[A-Za-z_(\[]|\s*\(|\s*:)", body):
            if m.group(1):
                result["prefix_uses"] += 1
    used_no_prefix = set()
    for kw in sorted(NEED_GENESIS):
        for m in re.finditer(r"(?<!genesis )\b" + kw + r"\b(?=\s+[A-Za-z_(\[]|\s*:)", body):
            # bỏ dòng khai báo Genesis:/Sanction: (mục đã có tên ngay sau)
            used_no_prefix.add(kw)
    for kw in sorted(used_no_prefix):
        if kw not in g_entries and not any(e.rstrip(";") == kw for e in g_entries):
            result["add_genesis"].append(kw + ";")

    result["no_sanction_block"] = not sblocks and bool(result["add_sanction"])
    result["no_genesis_block"] = not gblocks and bool(result["add_genesis"])
    return result


def main():
    files = []
    for dp, dn, fn in os.walk(ROOT):
        dn[:] = [d for d in dn if d not in (".git", "build", "node_modules")]
        rel_dir = os.path.relpath(dp, ROOT).replace(os.sep, "/")
        if rel_dir == "modules" or rel_dir.startswith("modules/"):
            continue  # module có sẵn: được miễn kiểm cấp phép cho khai báo bên trong
        for f in fn:
            if f.endswith(".veldanava"):
                files.append(os.path.join(dp, f))
    files.sort()
    totals = {"files_changed": 0, "add_sanction": 0, "replace_sanction": 0, "add_genesis": 0,
              "no_sanction_block": 0, "no_genesis_block": 0, "prefix_uses": 0}
    for p in files:
        if "/tests/negative/" in "/" + os.path.relpath(p, ROOT).replace(os.sep, "/"):
            totals.setdefault("skipped_negative", 0)
            totals["skipped_negative"] += 1
            continue  # tệp negative: duyệt riêng, không áp tự động
        r = analyze(p)
        totals["prefix_uses"] += r["prefix_uses"]
        if not (r["add_sanction"] or r["replace_sanction"] or r["add_genesis"]):
            continue
        totals["files_changed"] += 1
        totals["add_sanction"] += len(r["add_sanction"])
        totals["replace_sanction"] += len(r["replace_sanction"])
        totals["add_genesis"] += len(r["add_genesis"])
        totals["no_sanction_block"] += int(r["no_sanction_block"])
        totals["no_genesis_block"] += int(r["no_genesis_block"])
        rel = os.path.relpath(p, ROOT)
        print(f"{rel}")
        for x in r["add_sanction"]:
            print(f"    Sanction: + {x}")
        for old, new in r["replace_sanction"]:
            print(f"    Sanction: {old} -> {new}")
        for x in r["add_genesis"]:
            print(f"    Genesis:  + {x}")
        if r["no_sanction_block"]:
            print("    (chưa có khối Sanction: -> tạo mới sau #Beginning_Eden)")
        if r["no_genesis_block"]:
            print("    (chưa có khối Genesis: -> tạo mới)")
    print("\n== TỔNG ==")
    for k, v in totals.items():
        print(f"{k}: {v}")


if __name__ == "__main__":
    main()
