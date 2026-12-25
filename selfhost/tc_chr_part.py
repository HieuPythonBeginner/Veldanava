"""Hàm tc_chr (mã ký tự -> chuỗi một ký tự) lấy từ selfhost/typechecker/tc_gen.veldanava.

Parser và bộ kiểm quyền sở hữu dùng tc_chr để in dòng mới khi ghi ra stderr (diag_out). Các bản dựng
đứng riêng (parser/check.py, parser/check_msgs.py, ownership/check.py) ghép thêm đoạn này để biên dịch được.
"""
import re
import sys
from pathlib import Path

TC_GEN = Path(__file__).resolve().parent / "typechecker" / "tc_gen.veldanava"


def tc_chr_text() -> str:
    s = TC_GEN.read_text(encoding="utf-8")
    m = re.search(r"^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke tc_chr\(.*?(?=^(?:(?:Omniversal_Providence|Genesis_Imperium|Celestial_Innheritance) )?invoke |\Z)", s, re.M | re.S)
    if not m:
        sys.exit("không tìm thấy tc_chr trong tc_gen.veldanava")
    return m.group(0)
