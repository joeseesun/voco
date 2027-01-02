#!/usr/bin/env bash
# [INPUT]: 固定摘要的 Blood、sherpa-onnx 和 SenseVoice。使用 Ubuntu 24.04 amd64。
# [OUTPUT]: 两种包共用启动器和发布者公钥。生成带离线模型的 deb、便携压缩包和对应摘要。
# [POS]: 共享词典随 Linux 独立静态库构建。此脚本不发布。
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
export BLOOD_CPU=x86-64 BLOOD_CC=clang-18
cp Native/linux/package.blood "$logic/"
cp src/core.blood Native/linux/dictation.blood "$logic/src/"
(
  cd "$logic"
  "$blood" check
  "$blood" test
  "$blood" build --release --emit staticlib --emit-header voco.h -o libvoco.a
)
fetch https://github.com/k2-fsa/sherpa-onnx/releases/download/v1.13.3/sherpa-onnx-v1.13.3-linux-x64-shared-no-tts-lib.tar.bz2 sherpa.tbz 36e2d6be206b60e352aa3f495c3f37d91081fe3c803630411d7bc99d4d3c8480 sdk
cp -a "$out/sdk/lib/"*.so* "$pack/"
clang++-18 -std=c++17 -O2 -Wall -DVOCO_VERSION="\"$version\"" Native/linux/main.cpp \
  -I"$logic" "$logic/libvoco.a" -L"$pack" -lsherpa-onnx-c-api \
  -Wl,--disable-new-dtags,-rpath,'$ORIGIN' -Wl,-rpath-link,"$pack" \
  $(pkg-config --cflags --libs gtk+-3.0 xtst x11) -ldl -lm -pthread -o "$pack/voco-bin"
strip "$pack/voco-bin"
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
Depends: libc6 (>= 2.39), libstdc++6, libgtk-3-0t64, libglib2.0-0t64, libxtst6, libx11-6, pulseaudio-utils, python3 (>= 3.12), curl, ca-certificates, openssl
Recommends: fonts-noto-cjk
Description: Offline desktop dictation using SenseVoice and Blood
EOF
cd "$out/release"
name="Voco-$version-linux-x64"
dpkg-deb --root-owner-group -Zgzip -z3 --build "$root" "$name.deb"
tar -C "$root/usr/lib" -cf - voco | gzip -2 >"$name.tar.gz"
for file in "$name.deb" "$name.tar.gz"; do sha256sum "$file" | tee "$file.sha256"; done
