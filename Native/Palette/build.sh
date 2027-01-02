#!/bin/bash
# [INPUT]: 使用本机 SDK、Voco 图标和 Developer ID。
# [OUTPUT]: 按目标架构生成面板。独立构建另生成注册工具。
# [POS]: 嵌入模式由主包统一签名。构建不注册输入源。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/../.."
out="${1:-$PWD/build/Palette}"
app="$out/Voco Palette.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp Native/Palette/Info.plist "$app/Contents/"
sips -z 32 32 assets/voco-icon-default.png --out "$app/Contents/Resources/Voco.png" >/dev/null
arch="${VOCO_ARCH:-$(uname -m)}"
xcrun clang -arch "$arch" -Wall -Werror -fobjc-arc -O2 -mmacosx-version-min=15.0 -framework AppKit -framework InputMethodKit -framework Carbon -framework Security Native/Palette/main.m -o "$app/Contents/MacOS/VocoPalette"
test "$(lipo -archs "$app/Contents/MacOS/VocoPalette")" = "$arch"
if [[ "${2:-}" == --embed ]]; then exit 0; fi
xcrun clang -arch "$arch" -Wall -Werror -fobjc-arc -O2 -framework Foundation -framework Carbon Native/Palette/source.m -o "$out/source"
codesign --force --timestamp --options runtime --sign "Developer ID Application: xiangyang qiao (BRCU3DPFH4)" "$app"
codesign --force --timestamp --options runtime --identifier ai.qiaomu.voco.palette.source --sign "Developer ID Application: xiangyang qiao (BRCU3DPFH4)" "$out/source"
codesign --verify --strict "$out/source"
codesign --verify --strict "$app"
