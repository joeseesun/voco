#!/bin/bash
# [INPUT]: 读取 VOCO_ARCH、固定摘要和本地静态库缓存。
# [OUTPUT]: Cargo 产物隔离在 .voco-sdk/cargo。编译本机 Agent 静态库。准备目标架构的 SherpaONNX、TinyASR 与 VAD。
# [POS]: 构建和测试共用同一 SDK。切换架构时更换静态库。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
assets="$root/../voco-assets"
sdk="$root/.voco-sdk"
mkdir -p "$assets"

fetch_verified() {
  local path="$assets/$1" expected="$2" url="$3"
  if [[ ! -f "$path" ]]; then
    curl --fail --location --retry 3 --continue-at - --output "$path.part" "$url"
    echo "$expected  $path.part" | shasum -a 256 -c -
    mv "$path.part" "$path"
  fi
  echo "$expected  $path" | shasum -a 256 -c -
}

case "${VOCO_ARCH:-$(uname -m)}" in
  arm64)
    archive=sherpa-static.tbz
    platform=arm64
    triple=aarch64-apple-darwin
    digest=49105e206cf229f1c4cb4707275bc904874c899a1304c506707ba56b40580123 ;;
  x86_64)
    archive=sherpa-x64.tbz
    platform=x64
    triple=x86_64-apple-darwin
    digest=887803fc313c49601916172e981d824074b157f426c9af2106deabb9bd7d1af4 ;;
  *) echo 'VOCO_ARCH 只支持 arm64 或 x86_64' >&2; exit 1 ;;
esac
fetch_verified "$archive" "$digest" "https://github.com/k2-fsa/sherpa-onnx/releases/download/v1.13.3/sherpa-onnx-v1.13.3-osx-$platform-static-no-tts-lib.tar.bz2"
mkdir -p "$sdk"
if [[ ! -f "$sdk/lib/libsherpa-onnx-c-api.a" || ! -f "$sdk/$archive.ready" ]]; then
  rm -f "$sdk/"*.ready
  tar xjf "$assets/$archive" -C "$sdk" --strip-components 1
  touch "$sdk/$archive.ready"
fi

bash "$root/Native/cargo.sh" --locked --release --target "$triple" --manifest-path "$root/Native/agent/Cargo.toml" --lib
cp "$sdk/cargo/$triple/release/libvoco_agent.a" "$sdk/lib/"
tiny_dir="$root/Native/tinyasr"
bash "$root/Native/cargo.sh" --locked --manifest-path "$tiny_dir/Cargo.toml" --release --target "$triple" --features "std,c-api"
cp "$sdk/cargo/$triple/release/libtinyasr.a" "$sdk/lib/"
# Decompress bundled Silero VAD for TinyASR
vad_gz="$root/assets/tinyasr/silero_vad.onnx.gz"
vad_out="$sdk/silero_vad.onnx"
if [[ -f "$vad_gz" && ( ! -f "$vad_out" || "$vad_gz" -nt "$vad_out" ) ]]; then
  gzip -dc "$vad_gz" > "$vad_out.part"
  mv "$vad_out.part" "$vad_out"
fi
echo "Prepared .voco-sdk (SherpaONNX + TinyASR) and verified assets in $assets"
