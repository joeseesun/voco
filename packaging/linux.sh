#!/usr/bin/env bash
# [INPUT]: 固定摘要的 Blood、sherpa-onnx 和 SenseVoice。使用 Ubuntu 24.04 amd64。
# [OUTPUT]: 两种包共用启动器和发布者公钥。生成带离线模型的 deb、便携压缩包和对应摘要。
# [POS]: 使用共享 Blood 桌面和独立预览词库。此脚本不发布。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
version=$(awk -F'"' '/version:/{print $2}' Native/linux/package.blood)
out="$PWD/build/linux"
root="$out/root"
pack="$root/usr/lib/voco"
logic="$out/logic"
mkdir -p "$out"/{compiler,sdk,release} "$logic/src" "$pack/Notices" "$root"/{DEBIAN,usr/bin,usr/share/applications,usr/share/icons/hicolor/256x256/apps}
fetch() {
  curl --fail --location --silent --show-error --retry 3 "$1" -o "$out/$2"
  echo "$3  $out/$2" | sha256sum -c -
  if [[ $4 == compiler ]]; then
    tar xf "$out/$2" -C "$out/$4"
  else
    tar xf "$out/$2" -C "$out/$4" --strip-components=1
  fi
}
fetch https://github.com/anomalyco/blood/releases/download/v0.0.30/blood-0.0.30-linux-x86_64.tar.gz blood.tgz 634709a5df3dcea0b6922ad6d48c426cfe92987f1457c4a13e678ab4915cf1ab compiler
blood=$(find "$out/compiler" -type f -name blood -print -quit)
test -x "$blood" || { ls -l "$out/compiler"; exit 1; }
export BLOOD_CPU=x86-64 BLOOD_CC=clang-19
cp Native/linux/package.blood "$logic/"
cp src/core.blood Native/linux/dictation.blood "$logic/src/"
(
  cd "$logic"
  "$blood" check
  "$blood" test
  "$blood" build --release --emit cdylib --emit-header voco.h -o libvoco-text.so
)
fetch https://github.com/k2-fsa/sherpa-onnx/releases/download/v1.13.3/sherpa-onnx-v1.13.3-linux-x64-shared-no-tts-lib.tar.bz2 sherpa.tbz 36e2d6be206b60e352aa3f495c3f37d91081fe3c803630411d7bc99d4d3c8480 sdk
cp -a "$out/sdk/lib/"*.so* "$pack/"
mkdir -p "$pack/assets" "$out/bridge" "$out/wgpu"
curl --fail --location --silent --show-error --retry 3 https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-linux-x86_64-release.zip -o "$out/wgpu.zip"
echo "95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a  $out/wgpu.zip" | sha256sum -c -
unzip -oq "$out/wgpu.zip" -d "$out/wgpu"
cp "$out/wgpu/lib/libwgpu_native.so" "$pack/"
cp "$logic/libvoco-text.so" "$pack/"
cp -R assets/{icons,sounds} "$pack/assets/"
cp Native/linux/fonts.conf "$pack/"
FONTCONFIG_FILE="$pack/fonts.conf" fc-match -f "%{family}\n" sans-serif | grep -F "Noto Sans CJK SC"
cp assets/*-256.png "$pack/assets/"
cp Native/Notices/{Agent,Lucide,LobeHub,JSON,WgpuNative}.txt "$pack/Notices/"
# Blood 清空 CPATH。显式要求窗口渲染器，缺头文件直接失败。
mkdir -p "$out/wgpu/bin"
cat > "$out/wgpu/bin/wgpu-clang" <<'CC'
#!/bin/sh
prefix="$(dirname "$0")/.."
exec /usr/bin/clang-19 -DUI_LINUX_HAS_WGPU=1 -I"$prefix/include" -L"$prefix/lib" -Wl,-rpath,"$prefix/lib" "$@"
CC
chmod 755 "$out/wgpu/bin/wgpu-clang"
export BLOOD_CC="$out/wgpu/bin/wgpu-clang" LIBRARY_PATH="$pack"
export PATH="$out/bridge:$PATH"
ln -sf "$(command -v clang-19)" "$out/bridge/clang"
cargo build --locked --release --manifest-path Native/agent/Cargo.toml --target-dir "$out/rust"
cp "$out/rust/release/libvoco_agent.a" "$out/bridge/"
cp "$out/rust/release/voco-cli" "$pack/"
ln -sfn ../lib/voco/voco-cli "$root/usr/bin/voco-cli"
flags=(-std=c++17 -O2 -Wall -DVOCO_VERSION="\"$version\"" -I"$logic" -L"$pack" -Wl,--disable-new-dtags,-rpath,'$ORIGIN' -Wl,-rpath-link,"$pack")
clang++-19 "${flags[@]}" Native/linux/launcher.cpp -lvoco-text -lsherpa-onnx-c-api \
  $(pkg-config --cflags --libs gio-2.0) -pthread -o "$pack/voco-bin"
clang++-19 "${flags[@]}" -shared -fPIC -Wl,-z,defs Native/linux/{main,system,services}.cpp \
  -lvoco-text -lsherpa-onnx-c-api $(pkg-config --cflags --libs gtk+-3.0 gio-unix-2.0 xtst x11 libsecret-1) \
  -lcurl -pthread -o "$pack/libvoco-linux.so"
cp "$pack/libvoco-linux.so" "$out/bridge/"
"$blood" build --release -o "$pack/voco-ui"
patchelf --force-rpath --set-rpath '$ORIGIN' "$pack/voco-ui"
readelf -d "$pack/voco-ui" | grep libwgpu_native
strip "$pack/voco-bin" "$pack/libvoco-linux.so" "$pack/voco-ui"
ldd "$pack/voco-ui" | tee "$out/desktop-linked.txt"
if grep 'not found' "$out/desktop-linked.txt";then exit 1;fi
install -m755 Native/linux/update.py "$pack/voco"
cp packaging/windows-public.pem "$pack/update.pem"
echo "$version" > "$pack/version"
ldd "$pack/voco-bin" > "$out/linked.txt"
if grep 'not found' "$out/linked.txt"; then exit 1; fi
"$pack/voco-bin" --version
mkdir -p "$out/model"
fetch https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17.tar.bz2 model.tbz 7d1efa2138a65b0b488df37f8b89e3d91a60676e416f515b952358d83dfd347e model
cp "$out/model/"{model.int8.onnx,tokens.txt} "$pack/"
echo "c71f0ce00bec95b07744e116345e33d8cbbe08cef896382cf907bf4b51a2cd51  $pack/model.int8.onnx" | sha256sum -c -
echo "f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc  $pack/tokens.txt" | sha256sum -c -
cp assets/voco-icon-default-256.png "$pack/voco.png"
cp "$pack/voco.png" "$root/usr/share/icons/hicolor/256x256/apps/voco.png"
cp LICENSE Native/linux/README.md "$pack/"
cp Native/Notices/{SenseVoice,SherpaONNX,ONNXRuntime,Blood,Upstream-MIT,Unicode}.txt Native/Notices/Blood-Third-Party.md "$pack/Notices/"
sed -e '/^Optional downloads/,$d' -e "s|/tree/v.*|/tree/linux-v$version|" -e "s/Voco [0-9.]* /Voco $version /" -e 's/(bundled on Windows, downloaded on macOS)/(bundled on Linux)/' Native/Notices/Sources.txt > "$pack/Notices/Sources.txt"
ln -sfn ../lib/voco/voco "$root/usr/bin/voco"
cat > "$root/usr/share/applications/ai.qiaomu.voco.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Voco
Comment=Offline dictation
Comment[zh_CN]=本机语音输入
Exec=voco
Icon=voco
Terminal=false
Categories=AudioVideo;Audio;Utility;
EOF
cat > "$root/DEBIAN/control" <<EOF
Package: voco
Version: $version-1
Architecture: amd64
Section: sound
Priority: optional
Maintainer: Voco <3236682+joeseesun@users.noreply.github.com>
Homepage: https://voco.qiaomu.ai/
Installed-Size: $(du -sk "$root/usr" | cut -f1)
Depends: libc6 (>= 2.39), libstdc++6, libgtk-3-0t64, libglib2.0-0t64, libxtst6, libx11-6, pulseaudio-utils, libsecret-1-0, libcurl4t64, libxcb-randr0, libxkbcommon0, libwayland-client0, libvulkan1, mesa-vulkan-drivers, espeak-ng, python3 (>= 3.12), curl, ca-certificates, openssl, fonts-noto-cjk
Description: Offline desktop dictation using SenseVoice and Blood
EOF
cd "$out/release"
name="Voco-$version-linux-x64"
dpkg-deb --root-owner-group -Zgzip -z3 --build "$root" "$name.deb"
tar -C "$root/usr/lib" -cf - voco | gzip -2 >"$name.tar.gz"
for file in "$name.deb" "$name.tar.gz"; do sha256sum "$file" | tee "$file.sha256"; done
