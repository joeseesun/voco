#!/bin/bash
# [INPUT]: 链接 AudioToolbox。读取本地构建产物和安装的模型，缺少模型时使用正式下载流程。
# [OUTPUT]: 测试应用同时挂载包内插件。写出已检查采样率、时长、峰值的试听 WAV。
# [POS]: 在独立可执行文件中加载签名应用的运行库。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
app="${1:-$PWD/build/Voco.app}"
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
dest="$dir/Voices.app/Contents"
mkdir -p "$dest/MacOS" build/samples
for part in Resources Frameworks PlugIns; do
  [[ -d "$app/Contents/$part" ]] || continue
  ln -s "$(cd "$app/Contents/$part" && pwd)" "$dest/$part"
done
xcrun clang -std=c23 -fobjc-arc -Wno-nullability-completeness -framework AppKit -framework ScreenCaptureKit -framework AVFoundation -framework Speech \
  -framework ApplicationServices -framework CoreAudio -framework AudioToolbox -framework Security -framework QuartzCore \
  -framework CoreText -framework ImageIO -framework ServiceManagement -lz -Wl,-undefined,dynamic_lookup \
  tests/voices.m -o "$dest/MacOS/Voices"
VOCO_SAMPLES="$PWD/build/samples" "$dest/MacOS/Voices"
