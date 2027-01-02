#!/bin/bash
# [INPUT]: 读取已校验的 Sparkle 分发包、目标架构和待签名的 Voco.app。
# [OUTPUT]: 装入更新框架、许可和对应架构的清单地址。缓存发版工具。
# [POS]: 所有 Mac 包共用签名源。定制包使用独立构建号避开标准差分。密钥留在发布者的钥匙串。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
app="${1:?Voco.app}"
case "${VOCO_ARCH:-}" in arm64|x86_64) ;; *) exit 1 ;; esac
name=Sparkle-for-Swift-Package-Manager.zip
digest=4c2e48a3e50ebcc2c88a58a4c7264a1a99c3c31857ce754357afb9cdb323022a
cache="$HOME/Library/Caches/org.swift.swiftpm/artifacts/https___github_com_sparkle_project_Sparkle_releases_download_2_10_1_Sparkle_for_Swift_Package_Manager_zip"
sdk="$PWD/.voco-sdk/sparkle"
archive="$PWD/.voco-sdk/$name"
if [[ -f "$cache" ]]; then archive="$cache"; fi
if [[ ! -f "$archive" ]]; then
    curl -fsSL --retry 3 "https://github.com/sparkle-project/Sparkle/releases/download/2.10.1/$name" -o "$archive.part"
    echo "$digest  $archive.part" | shasum -a 256 -c -
    mv "$archive.part" "$archive"
fi
echo "$digest  $archive" | shasum -a 256 -c -
ditto -xk "$archive" "$sdk"
framework="$app/Contents/Frameworks/Sparkle.framework"
ditto "$sdk/Sparkle.xcframework/macos-arm64_x86_64/Sparkle.framework" "$framework"
cp "$sdk/LICENSE" "$app/Contents/Resources/Notices/Sparkle.txt"
plist="$app/Contents/Info.plist"
if [[ -d "$app/Contents/PlugIns/NeuTTS.bundle" ]]; then
    # 定制包没有对应的公开差分基线。下个整数构建号仍然更高。
    base="$(plutil -extract CFBundleVersion raw "$plist")"
    [[ "$base" =~ ^[0-9]+$ ]]
    plutil -replace CFBundleVersion -string "$base.1" "$plist"
fi
plutil -insert SUFeedURL -string "https://voco.qiaomu.ai/updates/macos-$VOCO_ARCH.xml" "$plist"
plutil -insert SUPublicEDKey -string 'JLeqS/hHdoBJOEPJ6Xs3XvZgg3y+R8VOoml9ggEorBI=' "$plist"
plutil -insert SUScheduledCheckInterval -integer 21600 "$plist"
for flag in SUEnableAutomaticChecks SUAutomaticallyUpdate SUVerifyUpdateBeforeExtraction SURequireSignedFeed; do
    plutil -insert "$flag" -bool true "$plist"
done
