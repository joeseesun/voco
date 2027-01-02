#!/bin/bash
# [INPUT]: 使用本机 Blood 和 Native/prepare.sh 的静态库。
# [OUTPUT]: Cargo 产物隔离在 .voco-sdk/cargo。在隔离用户目录联调 CLI 和 MCP。在隔离用户目录核对应用场景跨进程读取。联调 CLI 和 MCP。测试 Windows 修饰键、归档与日用版本核对。校验 Mac 权限说明，执行类型检查、测试和 lint。
# [POS]: 在干净检出上自动准备本机架构的依赖。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$HOME/.local/blood:$PATH"
python3 packaging/check_mac_identity.py
python3 tests/integration.py
work="$(mktemp -d)"
trap 'rm -f "$work/modifier_keys"; rmdir "$work"' EXIT
xcrun clang++ -std=c++17 -Wall -Werror tests/modifier_keys.cpp -o "$work/modifier_keys"
"$work/modifier_keys"
VOCO_ARCH="$(uname -m)" bash Native/prepare.sh
blood check
blood test
blood lint
python3 tests/app_scenes.py
bash Native/cargo.sh --locked --release --manifest-path Native/agent/Cargo.toml --bin voco-cli
python3 tests/agent.py .voco-sdk/cargo/release/voco-cli
