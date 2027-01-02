#!/bin/bash
# [INPUT]: 本机 AppKit 与 InputMethodKit。
# [OUTPUT]: 用替身测试自动启用。在隔离目录测试面板。传入签名包时加测安装。
# [POS]: 只编译测试进程，不启用输入源。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
xcrun clang -fobjc-arc -framework AppKit -framework Carbon -framework InputMethodKit -framework Security tests/palette.m -o "$dir/palette"
CFFIXED_USER_HOME="$dir" "$dir/palette"
if [[ $# -gt 0 ]]; then
  xcrun clang -fobjc-arc -framework AppKit -framework Carbon -framework Security tests/palette_install.m -o "$dir/install"
  CFFIXED_USER_HOME="$dir" "$dir/install" "$@"
fi
