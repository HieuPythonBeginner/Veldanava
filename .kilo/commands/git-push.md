# Git Push Guide

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ, có thể dùng cú pháp cũ (đã có bảng đổi tên Veldanava). Tên từ khóa hiện tại: [KEYWORDS.md](../../docs/KEYWORDS.md).

## Standard build & push:
```bash
# Build
cmake --build build --target veldanc

# Add all changes
git add .

# Commit
git commit -m "your message"

# Push
git push origin main
```

## Initial setup (once):
```bash
ssh-keygen -t ed25519 -C "email@example.com"
# Add public key to GitHub Settings → SSH and GPG keys

git remote set-url origin git@github.com:HieuPythonBeginner/Veldanava.git
```