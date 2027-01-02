#!/bin/bash
# [INPUT]: 使用本机 SDK、Voco 图标和 Developer ID。
# [OUTPUT]: 在指定目录生成独立面板和注册工具。不安装或切换键盘。
# [POS]: 仅供本机测试构建。公开包不自动安装输入源。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/../.."
out="${1:-$PWD/build/Palette}"
app="$out/Voco Palette.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp Native/Palette/Info.plist "$app/Contents/"
sips -z 32 32 assets/voco-icon-default.png --out "$app/Contents/Resources/Voco.png" >/dev/null
xcrun clang -Wall -Werror -fobjc-arc -O2 -mmacosx-version-min=15.0 -framework AppKit -framework InputMethodKit -framework Carbon -framework Security Native/Palette/main.m -o "$app/Contents/MacOS/VocoPalette"
xcrun clang -Wall -Werror -fobjc-arc -O2 -framework Foundation -framework Carbon Native/Palette/source.m -o "$out/source"
codesign --force --timestamp --options runtime --sign "Developer ID Application: xiangyang qiao (BRCU3DPFH4)" "$app"
codesign --force --timestamp --options runtime --identifier ai.qiaomu.voco.palette.source --sign "Developer ID Application: xiangyang qiao (BRCU3DPFH4)" "$out/source"
codesign --verify --strict "$out/source"
codesign --verify --strict "$app"
