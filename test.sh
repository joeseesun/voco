#!/bin/bash
# [INPUT]: 使用本机 Blood 和 Native/prepare.sh 的静态库。
# [OUTPUT]: 校验 Mac 权限说明，执行类型检查、测试和 lint。
# [POS]: 在干净检出上自动准备本机架构的依赖。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$HOME/.local/blood:$PATH"
python3 packaging/check_mac_identity.py
VOCO_ARCH="$(uname -m)" bash Native/prepare.sh
blood check
blood test
blood lint
