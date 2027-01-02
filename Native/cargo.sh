#!/bin/bash
# [INPUT]: 接收 Mac 端构建参数。沿用项目选择的 Rust 工具链。
# [OUTPUT]: 将 Cargo 产物放到当前工作树的 .voco-sdk/cargo。
# [POS]: 避免 Blood 扫描 Native 时遇到超出缓存上限的静态库。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
builder=cargo
# 这个 Cargo 变体忽略 --target-dir。只为本次构建选用 rustup 的 Cargo。
if [[ "$(cargo --version)" == *huacnlee/cargo* ]]; then
  builder="$(rustup which cargo)"
fi
exec "$builder" build --target-dir "$root/.voco-sdk/cargo" "$@"
