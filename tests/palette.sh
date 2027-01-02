#!/bin/bash
# [INPUT]: 本机 AppKit 与 InputMethodKit。
# [OUTPUT]: 在隔离目录运行面板测试。
# [POS]: 只编译测试进程，不启用输入源。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")/.."
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
xcrun clang -fobjc-arc -framework AppKit -framework Carbon -framework InputMethodKit -framework Security tests/palette.m -o "$dir/palette"
CFFIXED_USER_HOME="$dir" "$dir/palette"
