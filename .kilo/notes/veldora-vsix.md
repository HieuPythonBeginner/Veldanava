# Extension Release Notes

> **Lưu ý:** tài liệu này là ghi chú nội bộ/kế hoạch cũ, có thể dùng cú pháp cũ (đã có bảng đổi tên Veldanava). Tên từ khóa hiện tại: [KEYWORDS.md](../../docs/KEYWORDS.md).

## Always delete old VSIX before packaging new version

When updating any VS Code extension in this repo, **always remove old `.vsix` files** before running `vsce package`.

Old VSIX files to clean up (recursive search):
```
**/extensions/*/*.vsix
```

Keep only the latest versioned VSIX for each extension.

This prevents accidentally uploading outdated builds to the marketplace.

### Extensions affected
- `Veldora/extensions/veldora-language-support/*.vsix`
- `Velgrynd/extensions/velgrynd-language-support/*.vsix`
- `Velzard/extensions/velzard-language-support/*.vsix`
- `Veldanava/extensions/*/*.vsix`
