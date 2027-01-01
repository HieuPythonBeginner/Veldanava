#!/usr/bin/env bash
# Giai đoạn 5: tự biên dịch trình biên dịch native Veldanava.
#
# Dùng: VELDANC=/đường/veldanc selfhost/native/bootstrap.sh [thư mục làm việc]
#
# Các bước (artifact nằm ngoài repo, mặc định /tmp/veldanava-bootstrap):
#   1. build_gen.py ghép bộ biên dịch thành cg.veldanava, rồi C++ veldanc biên dịch ra G1.
#   2. G1 biên dịch chính cg.veldanava ra G2 (trình biên dịch tự dịch chính nó).
#   3. G2 biên dịch cg.veldanava ra G3.
#   4. Kiểm: G1 == G2 (từng byte) và G2 == G3 (điểm cố định).
#   5. check_gen.py (Linux, và đích windows-x64 so byte PE) và errcmp.py chạy với G2 thay cho bản C++.
#
# Phải chạy từ gốc repo hoặc qua script này: Incorporate nạp modules/ theo đường dẫn tương đối cwd.
set -euo pipefail

if [[ -z "${VELDANC:-}" ]]; then
    echo "Cần biến VELDANC trỏ tới veldanc đã biên dịch (C++)." >&2
    exit 2
fi

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
W="${1:-/tmp/veldanava-bootstrap}"
mkdir -p "$W"
cd "$ROOT"

echo "== 1. ghép và biên dịch G1 (bằng C++ veldanc)"
VELDANC="$VELDANC" python3 selfhost/native/build_gen.py "$W/cg.veldanava"
G1="$W/cg.veldanava.bin"

echo "== 2. G1 biên dịch chính trình biên dịch -> G2"
"$G1" "$W/cg.veldanava" "$W/g2.elf"

echo "== 3. G2 biên dịch chính trình biên dịch -> G3"
"$W/g2.elf" "$W/cg.veldanava" "$W/g3.elf"

echo "== 4. kiểm điểm cố định"
cmp "$G1" "$W/g2.elf" && echo "G1 == G2 (từng byte)"
cmp "$W/g2.elf" "$W/g3.elf" && echo "G2 == G3 (điểm cố định)"

echo "== 5. đối chiếu với C++ bằng G2"
VELDANC="$VELDANC" python3 selfhost/native/check_gen.py "$W/g2.elf"
CHECK_TARGET=windows-x64 VELDANC="$VELDANC" python3 selfhost/native/check_gen.py "$W/g2.elf"
VELDANC="$VELDANC" GEN="$W/g2.elf" python3 selfhost/native/errcmp.py
VELDANC="$VELDANC" GEN="$W/g2.elf" python3 selfhost/native/check_usermod.py
VELDANC="$VELDANC" GEN="$W/g2.elf" SHOW=20 python3 selfhost/native/check_diag.py

echo "BOOTSTRAP OK: $W/g2.elf"
