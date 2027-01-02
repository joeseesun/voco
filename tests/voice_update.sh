#!/bin/bash
# [INPUT]: 接收 Developer ID 定制包和同架构标准包。
# [OUTPUT]: 在隔离主目录验证插件保留。可选复用已下载的模型进行实际合成。
# [POS]: 不修改应用或用户数据，不播放音频。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
custom="${1:?定制版 Voco.app}"
standard="${2:?标准版 Voco.app}"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
support="$dir/Library/Application Support/Voco"
for app in "$custom" "$standard"; do
    codesign --verify --deep --strict "$app"
    [[ -f "$app/Contents/Frameworks/Sparkle.framework/Sparkle" ]]
    for flag in SUEnableAutomaticChecks SUAutomaticallyUpdate SURequireSignedFeed SUVerifyUpdateBeforeExtraction; do
        [[ "$(plutil -extract "$flag" raw "$app/Contents/Info.plist")" == true ]]
    done
done
for field in SUFeedURL SUPublicEDKey; do
    [[ "$(plutil -extract "$field" raw "$custom/Contents/Info.plist")" == "$(plutil -extract "$field" raw "$standard/Contents/Info.plist")" ]]
done
[[ "$(plutil -extract CFBundleVersion raw "$custom/Contents/Info.plist")" == "$(plutil -extract CFBundleVersion raw "$standard/Contents/Info.plist").1" ]]
[[ ! -e "$standard/Contents/PlugIns/NeuTTS.bundle" ]]
xcrun clang -std=c23 -fobjc-arc -framework Foundation -framework Security tests/voice_update.m -o "$dir/verify"
"$dir/verify" "$custom/Contents/PlugIns/NeuTTS.bundle" "$support"
if [[ "${VOCO_TEST_VOICE_REUSE:-0}" == 1 ]]; then
    for part in neutts-mini-1-554a5b36 tts-models; do
        ditto "$HOME/Library/Application Support/Voco/$part" "$support/$part"
    done
    VOCO_EXPECT_NEUTTS=1 CFFIXED_USER_HOME="$dir" HOME="$dir" bash tests/voices.sh "$standard"
fi
