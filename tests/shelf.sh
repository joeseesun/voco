#!/bin/bash
# [INPUT]: 链接 AudioToolbox。依赖 macOS SDK、ScreenCaptureKit、PDFKit 和 AppKit 图形会话。
# [OUTPUT]: 离屏恢复测试隔离偏好。拒绝未知离屏模式。VOCO_CLICK_OFFSCREEN=1 仅测点击粘贴。VOCO_RUNTIME_OFFSCREEN=1 时仅测离屏运行时。VOCO_SHELF_OFFSCREEN=1 时隔离位置偏好，测试离屏入口、列表和设置快捷键。默认分别执行终稿导出、设置窗口、写作工具和收纳篮集成测试。
# [POS]: 不调用语音引擎。未引用的识别符号延迟绑定。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -eu
cd "$(dirname "$0")/.."
# ==== 未知离屏参数不能回退到窗口测试 ====
for name in "${!VOCO_@}"; do
  case "$name" in
    VOCO_CLICK_OFFSCREEN|VOCO_RECOVERY_OFFSCREEN|VOCO_RUNTIME_OFFSCREEN|VOCO_SHELF_OFFSCREEN|VOCO_SHOT_OFFSCREEN) ;;
    VOCO_*_OFFSCREEN) echo "不支持的离屏测试参数 $name" >&2; exit 2 ;;
  esac
done
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
source_file=tests/shelf.m
if [[ "${VOCO_CLICK_OFFSCREEN:-0}" == 1 ]]; then source_file=tests/ready_click.m; fi
xcrun clang -std=c23 -fobjc-arc -framework AppKit -framework ScreenCaptureKit -framework UniformTypeIdentifiers -framework AVFoundation -framework Speech \
  -framework Carbon -framework ApplicationServices -framework CoreAudio -framework AudioToolbox -framework Security -framework QuartzCore \
  -framework PDFKit -framework CoreText -framework ImageIO -framework ServiceManagement -lz -Wl,-undefined,dynamic_lookup \
  "$source_file" -o "$dir/shelf"
if [[ "${VOCO_CLICK_OFFSCREEN:-0}" == 1 ]]; then
  CFFIXED_USER_HOME="$dir" "$dir/shelf"
  exit 0
fi
if [[ "${VOCO_RUNTIME_OFFSCREEN:-0}" == 1 || "${VOCO_RECOVERY_OFFSCREEN:-0}" == 1 ]]; then
  unset VOCO_SETTINGS_ONLY VOCO_SHOT_OFFSCREEN
  unset VOCO_SNAPSHOTS VOCO_WRITE_SHOTS VOCO_READ_SNAPSHOTS
  CFFIXED_USER_HOME="$dir" "$dir/shelf"
  exit 0
fi
unset VOCO_RUNTIME_OFFSCREEN
if [[ "${VOCO_SHELF_OFFSCREEN:-0}" == 1 ]]; then
  CFFIXED_USER_HOME="$dir" "$dir/shelf"
  exit 0
fi
if [[ "${VOCO_SHOT_OFFSCREEN:-0}" == 1 ]]; then
  unset VOCO_SETTINGS_ONLY VOCO_SNAPSHOTS
  CFFIXED_USER_HOME="$dir" "$dir/shelf"
  exit 0
fi
VOCO_SETTINGS_ONLY=1 "$dir/shelf"
VOCO_WRITING_ONLY=1 "$dir/shelf"
"$dir/shelf"
