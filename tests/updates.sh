#!/bin/bash
# [INPUT]: 接收与测试进程同架构的 Voco.app，可选测试清单和预期版本。
# [OUTPUT]: 在独立的临时应用中加载实际框架。指定清单时只请求更新信息。
# [POS]: 使用随机标识与隔离偏好，不启动 Voco 或安装更新。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ "$(lipo -archs "$1/Contents/MacOS/Voco")" != "$(uname -m)" ]]; then
    echo "请在与目标包同架构的 Mac 上运行 Sparkle 测试。" >&2
    exit 2
fi
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
dest="$dir/Probe.app/Contents"
mkdir -p "$dest/MacOS" "$dest/Frameworks"
ditto "$1/Contents/Frameworks/Sparkle.framework" "$dest/Frameworks/Sparkle.framework"
plist="$dest/Info.plist"
cp "$1/Contents/Info.plist" "$plist"
plutil -replace CFBundleExecutable -string Probe "$plist"
plutil -replace CFBundleIdentifier -string "ai.qiaomu.voco.test.$(uuidgen)" "$plist"
plutil -replace SUEnableAutomaticChecks -bool false "$plist"
plutil -replace SUAutomaticallyUpdate -bool false "$plist"
if [[ -n "${2:-}" ]]; then plutil -replace SUFeedURL -string "$2" "$plist"; fi
xcrun clang -std=c23 -fobjc-arc -framework AppKit tests/updates.m -o "$dest/MacOS/Probe"
codesign -s - "$dir/Probe.app"
CFFIXED_USER_HOME="$dir" "$dest/MacOS/Probe" ${3:+"$3"}
