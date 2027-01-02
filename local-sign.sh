#!/bin/bash
# [INPUT]: 读取应用、输入面板、内嵌朗读运行库、可选 NeuTTS 插件和更新框架。
# [OUTPUT]: 独立签名命令行，不授予音频输入权限。每个签名进程单独创建授权文件。由内向外签名，最后验证整包。
# [POS]: 复用本机 Developer ID，缺失时使用临时签名。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
app="${1:?usage: local-sign.sh <path-to-Voco.app>}"
palette="$app/Contents/Helpers/Voco Palette.app"
neu="$app/Contents/PlugIns/NeuTTS.bundle"
dev_id="Developer ID Application: xiangyang qiao (BRCU3DPFH4)"

ent="$(mktemp "${TMPDIR:-/tmp}/voco-ent.XXXXXX")"
trap 'rm -f "$ent"' EXIT
cat > "$ent" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>com.apple.security.device.audio-input</key><true/>
</dict>
</plist>
PLIST

if security find-identity -v -p codesigning 2>/dev/null | grep -F "$dev_id" >/dev/null 2>&1; then
  echo "Signing with $dev_id"
  codesign --force --options runtime --timestamp --sign "$dev_id" "$palette"
  codesign --force --options runtime --timestamp --sign "$dev_id" "$app/Contents/MacOS/voco-cli"
  if [[ -d "$neu" ]]; then codesign --force --options runtime --timestamp --sign "$dev_id" "$neu"; fi
  sparkle="$app/Contents/Frameworks/Sparkle.framework"
  if [[ -d "$sparkle" ]]; then
    base="$sparkle/Versions/B"
    for part in "$base"/XPCServices/*.xpc "$base/Autoupdate" "$base/Updater.app" "$sparkle"; do
      codesign --force --options runtime --timestamp --sign "$dev_id" "$part"
    done
  fi
  for lib in "$app"/Contents/Frameworks/*.dylib; do
    codesign --force --options runtime --timestamp --sign "$dev_id" "$lib"
  done
  codesign --force --options runtime --timestamp --entitlements "$ent" --sign "$dev_id" "$app"
else
  echo "Developer ID not found; ad-hoc signing $app"
  if [[ -d "$neu" ]]; then codesign --force --sign - "$neu"; fi
  codesign --force --sign - "$palette"
  codesign --force --sign - "$app/Contents/MacOS/voco-cli"
  for lib in "$app"/Contents/Frameworks/*.dylib; do codesign --force --sign - "$lib"; done
  codesign --force --entitlements "$ent" --sign - "$app"
fi
codesign --verify --deep --strict "$app"
