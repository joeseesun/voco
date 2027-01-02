#!/bin/bash
# [INPUT]: 使用 VOCO_ARCH、Blood、Xcode、Cargo 和 uv。
# [OUTPUT]: Cargo 产物隔离在 .voco-sdk/cargo。内嵌独立的 voco-cli。日用构建校验已装提交，签名前写入来源。按架构内嵌可选输入面板。打包标准版更新器、Pokka、听写提示音和许可。统一图标权限，校验应用身份和权限说明，再签名。
# [POS]: 打包 16 kHz 检测模型。默认从朗读模型包复用词典和音色。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$HOME/.local/blood:$PATH"

# ==== 日用版保留来源提交，普通测试和发行构建仍支持独立源码包 ====
daily_commit=""
if [[ "${VOCO_DAILY:-0}" == 1 ]]; then
  daily_commit="$(git rev-parse HEAD)"
  python3 packaging/check_integration.py --daily "$daily_commit"
fi

export VOCO_ARCH="${VOCO_ARCH:-$(uname -m)}"
case "$VOCO_ARCH" in
  arm64) triple=aarch64-apple-darwin ;;
  x86_64) triple=x86_64-apple-darwin ;;
  *) echo '仅支持 arm64 或 x86_64' >&2; exit 1 ;;
esac
export BLOOD_CPU=generic
dest="${1:-$PWD/build}"
mkdir -p "$dest"
stage="$(mktemp -d "$dest/.voco.XXXXXX")"
trap 'rm -rf "$stage"' EXIT
app="$stage/Voco.app"
mkdir -p "$app/Contents/"{MacOS,Resources,Resources/assets,Resources/assets/icons,Resources/TinyASR}

cp Info.plist "$app/Contents/"

# ==== 使用系统图标轮廓。展示图与程序图标使用同一资源 ====
cp assets/*-256.png "$app/Contents/Resources/assets/"
if xcrun --find ictool >/dev/null 2>&1; then
  stage_abs="$(cd "$stage" && pwd)"
  mkdir -p "$stage_abs/Voco.icon/Assets" "$stage_abs/alternate"
  cp assets/icon.json "$stage_abs/Voco.icon/"
  for variant in default comic; do
    res="$stage_abs/Voco.app/Contents/Resources"
    if [[ "$variant" == comic ]]; then res="$stage_abs/alternate"; fi
    sips -m "/System/Library/ColorSync/Profiles/Generic Gray Gamma 2.2 Profile.icc" \
      "assets/voco-icon-$variant.png" --out "$stage_abs/gray.png" >/dev/null
    sips -m "/System/Library/ColorSync/Profiles/sRGB Profile.icc" \
      "$stage_abs/gray.png" --out "$stage_abs/Voco.icon/Assets/mark.png" >/dev/null
    xcrun actool "$stage_abs/Voco.icon" --compile "$res" --platform macosx \
      --minimum-deployment-target 15.0 --app-icon Voco --target-device mac \
      --output-partial-info-plist "$stage_abs/$variant.plist" >/dev/null
    iconutil -c iconset "$res/Voco.icns" -o "$stage_abs/$variant.iconset"
    cp "$stage_abs/$variant.iconset/icon_128x128@2x.png" "$app/Contents/Resources/assets/voco-icon-$variant-256.png"
  done
  plutil -insert CFBundleIconName -string Voco "$app/Contents/Info.plist"
else
  # 旧版 Xcode 使用传统图标集。
  mkdir -p "$stage/Voco.iconset"
  for sz in 16 32 128 256 512; do
    sips -z "$sz" "$sz" assets/voco-icon-default.png --out "$stage/Voco.iconset/icon_${sz}x${sz}.png" >/dev/null
    sips -z $((sz * 2)) $((sz * 2)) assets/voco-icon-default.png --out "$stage/Voco.iconset/icon_${sz}x${sz}@2x.png" >/dev/null
  done
  iconutil --convert icns "$stage/Voco.iconset" --output "$app/Contents/Resources/Voco.icns"
fi

# ==== actool 生成的图标需对其他本机账户可读 ====
chmod 0644 "$app/Contents/Resources/Voco.icns"
if [[ -f "$app/Contents/Resources/Assets.car" ]]; then
  chmod 0644 "$app/Contents/Resources/Assets.car"
fi

# ==== 识别运行库与语音检测。首次启动另取 SenseVoice ====
bash Native/prepare.sh
uv run --python 3.12 --script packaging/vad.py "$PWD/.voco-sdk/silero_vad.onnx" "$app/Contents/Resources/TinyASR/silero_vad.onnx"
cp assets/icons/*.png "$app/Contents/Resources/assets/icons/"
mkdir -p "$app/Contents/Resources/assets/sounds"
for style in bubble wood bell pluck; do
  cp assets/sounds/"$style"-{start,stop,cancel}.wav "$app/Contents/Resources/assets/sounds/"
done
notices="$app/Contents/Resources/Notices"
mkdir -p "$notices"
cp Native/Notices/*.txt Native/Notices/Blood-Third-Party.md LICENSE "$notices/"

# ==== 推理库单独签名。权重由首次朗读按需准备 ====
bash Native/cargo.sh --target "$triple" --release --locked --manifest-path Native/reader/Cargo.toml
python3 Native/reader/prepare.py "$app" "$triple" "$PWD/.voco-sdk/cargo"

if [[ "${VOCO_NEUTTS:-0}" != 1 ]]; then
  bash packaging/sparkle.sh "$app"
fi

# Build release Blood binary
blood build --release --target "$triple" voco.main -o "$app/Contents/MacOS/Voco"

bash Native/cargo.sh --locked --release --target "$triple" --manifest-path Native/agent/Cargo.toml --bin voco-cli
cp ".voco-sdk/cargo/$triple/release/voco-cli" "$app/Contents/MacOS/"
for binary in "$app/Contents/MacOS/Voco" "$app/Contents/MacOS/voco-cli" "$app"/Contents/Frameworks/*.dylib; do
  test "$(lipo -archs "$binary")" = "$VOCO_ARCH"
done
bash Native/Palette/build.sh "$app/Contents/Helpers" --embed
python3 packaging/check_mac_identity.py "$app"
if [[ -n "$daily_commit" ]]; then
  python3 packaging/check_integration.py --daily "$daily_commit"
  plutil -insert VocoSourceCommit -string "$daily_commit" "$app/Contents/Info.plist"
fi
bash local-sign.sh "$app"
rm -rf "$dest/Voco.app"
mv "$app" "$dest/Voco.app"
echo "Built $dest/Voco.app"
