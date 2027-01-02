#!/bin/bash
# [INPUT]: 链接 AudioToolbox。构建后的 SDK 与已下载的模型目录。可选 16 kHz 单声道 PCM16 WAV。
# [OUTPUT]: 编译并运行本地模型测试，退出时清理副本。
# [POS]: 隔离网络和正式模型目录。无需启动应用。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
src="${1:-$HOME/Library/Application Support/Voco/models/SenseVoice}"
xcrun clang -std=c23 -fobjc-arc -Wno-nullability-completeness -framework AppKit -framework ScreenCaptureKit -framework AVFoundation -framework Speech \
  -framework ApplicationServices -framework CoreAudio -framework AudioToolbox -framework Carbon -framework Security -framework QuartzCore -framework Accelerate \
  -framework CoreML -framework CoreText -framework ImageIO -framework ServiceManagement -framework UniformTypeIdentifiers \
  -I Native/tinyasr/include tests/sensevoice.m Native/voco_asr.c .voco-sdk/lib/*.a -lc++ -lz -o "$dir/test"
"$dir/test" "$dir/models" "$src" "${@:2}"
