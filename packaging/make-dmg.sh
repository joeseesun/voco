#!/bin/bash
# [INPUT]: 使用已签名的 Voco.app、Swift 绘图脚本和 Finder 布局。
# [OUTPUT]: 生成并验证本地 Developer ID 签名的 Voco.dmg。
# [POS]: 构建结束后执行。不上传或发布安装包。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
dest="$(cd "${1:-build}" && pwd)"
app="$dest/Voco.app"
codesign --verify --deep --strict "$app"
identity="$(codesign -dv --verbose=3 "$app" 2>&1 | sed -n 's/^Authority=\(Developer ID Application: .*\)/\1/p')"
test -n "$identity" || { echo '请用 Developer ID 签名 Voco.app' >&2; exit 1; }
stage="$(mktemp -d "$dest/.dmg.XXXXXX")"
trap 'rm -rf "$stage"' EXIT
if [[ ! -x "$dest/.dmg-env/bin/dmgbuild" ]]; then
    uv venv "$dest/.dmg-env" --python 3.12
    uv pip install --python "$dest/.dmg-env/bin/python" dmgbuild==1.6.5
fi
swift packaging/background.swift "$stage"
tiffutil -cathidpicheck "$stage/sky.png" "$stage/sky@2x.png" -out "$stage/background.tiff"
"$dest/.dmg-env/bin/dmgbuild" -s packaging/layout.py -D app="$app" -D art="$stage/background.tiff" Voco "$stage/Voco.dmg"
codesign --sign "$identity" --timestamp "$stage/Voco.dmg"
codesign --verify --strict "$stage/Voco.dmg"
hdiutil verify "$stage/Voco.dmg"
mv "$stage/Voco.dmg" "$dest/Voco.dmg"
