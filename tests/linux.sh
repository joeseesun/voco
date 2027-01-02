#!/usr/bin/env bash
# [INPUT]: CI 隔离的 Xvfb、Weston 和虚拟声卡，以及离线模型自带的录音。
# [OUTPUT]: 验证后台 CLI 请求不打开窗口，二次启动恢复设置。模拟 Herdr 区分文字粘贴和图片粘贴。禁用联网检查并核对两种包的程序与启动器。验证中文标题、共享 Blood 各设置页、安装、两种语言、桌面快捷键、词典交付、焦点变化、取消和嵌套 Wayland 会话命令。
# [POS]: 仅限一次性 GitHub Linux runner，不操作日用桌面。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
[[ "$GITHUB_ACTIONS" = true && "$RUNNER_OS" = Linux && "$RUNNER_ENVIRONMENT" = github-hosted ]]
cd build/linux
trap 'DISPLAY="${host_display:-${DISPLAY:-}}" import -window root failure.png || true' ERR
export XDG_CONFIG_HOME="$PWD/config" XDG_RUNTIME_DIR="$(mktemp -d)"
mkdir -p portable
tar xzf release/*.tar.gz -C portable
voco --version
cmp /usr/lib/voco/voco portable/voco/voco
cmp /usr/lib/voco/voco-bin portable/voco/voco-bin
cmp /usr/lib/voco/voco-ui portable/voco/voco-ui
zh="$PWD/model/test_wavs/zh.wav"
voco --transcribe "$zh" | tee zh.txt
grep -P '\p{Han}' zh.txt
portable/voco/voco --transcribe model/test_wavs/en.wav | tee en.txt
grep -E '[a-zA-Z]{3}' en.txt
if voco --transcribe missing.wav; then exit 1; fi
mkdir -p "$XDG_CONFIG_HOME/Voco"
echo '{"auto":false}' > "$XDG_CONFIG_HOME/Voco/updates.json"
echo '{"asr_terms":"开饭→开放","sound_enabled":false,"agent_access":true,"agent_write":true}' > "$XDG_CONFIG_HOME/Voco/config.json"
export LIBGL_ALWAYS_SOFTWARE=1
voco --transcribe "$zh" | grep -F 开放
pulseaudio --start --exit-idle-time=-1
pactl load-module module-null-sink sink_name=voco rate=16000 channels=1
export PULSE_SOURCE=voco.monitor
openbox >openbox.log 2>&1 &
sleep 1
timeout 5 voco --status | grep -x stopped
voco &
pid=$!
sleep 1
wait_for() {
  for _ in {1..120}; do
    local current
    current=$(timeout 5 voco --status) || { echo "查询 $1 超时或失败"; return 1; }
    if [[ "$current" == "$1" ]]; then echo "$1"; return; fi
    kill -0 "$pid" || { wait "$pid"; exit 1; }
    sleep .12
  done
  echo "未进入 $1"
  exit 1
}
wait_for idle
sleep 1
import -window root settings.png
# 固定分辨率和 Openbox 下，四个中文字应占满标题宽度。缺字方框只占约 52 px。
width=$(convert settings.png -crop 130x37+450+142 +repage -colorspace gray -threshold 65% -trim -format '%w' info:)
echo "中文标题宽度 $width px"
(( width >= 76 && width <= 105 ))
# 只在隔离的 CI 桌面点击共享设置窗口，确认按钮确实控制录音。
window=$(xdotool search --onlyvisible --name '^Voco$' | head -1)
xdotool mousemove --window "$window" 690 171 click 1
wait_for recording
voco --cancel
wait_for idle
xdotool mousemove 50 50
/usr/bin/python3 - <<'PY' &
import gi
gi.require_version("Gtk","3.0")
from gi.repository import Gtk, Gdk
from pathlib import Path
windows=[]
def terminal_key(window, event):
    print("Herdr fixture", Gdk.keyval_name(event.keyval), int(event.state),flush=True)
    if event.keyval in (Gdk.KEY_v,Gdk.KEY_V) and event.state & Gdk.ModifierType.CONTROL_MASK:
        if event.state & Gdk.ModifierType.SHIFT_MASK:
            text=Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD).wait_for_text()
            if text:
                window.get_child().set_text(text)
        else:
            Path("image-paste").touch()
        return True
    return False
for i in (1,2,3):
    window=Gtk.Window(title=f"Fixture{i}")
    entry=Gtk.Entry()
    if i==3:
        window.connect("key-press-event",terminal_key)
    entry.connect("changed",lambda e,idx=i: Path(f"input{idx}").write_text(e.get_text()))
    window.add(entry)
    window.show_all()
    entry.grab_focus()
    windows.append(window)
Gtk.main()
PY
fixture=$!
activate() { timeout 8 xdotool search --onlyvisible --sync --name "^Fixture$1$" windowactivate --sync; sleep .25; }
hotkey() { xdotool key --clearmodifiers ctrl+alt+space; }
speak() {
  wait_for recording
  sleep .5
  paplay --device=voco "$zh"
  sleep .4
}
activate 1
hotkey
speak
import -window root hud.png
hotkey
wait_for idle
sleep .6
grep -F 开放 input1
cp input1 saved
activate 3
xdotool getactivewindow set_window --class herdr-app --classname herdr-app
xdotool search --onlyvisible --class "^herdr-app$"
hotkey
speak
hotkey
wait_for idle
sleep .6
test ! -e image-paste
grep -F 开放 input3
activate 1
hotkey
speak
activate 2
hotkey
wait_for idle
sleep .5
cmp input1 saved
test ! -f input2
import -window root main.png
voco --toggle
wait_for recording
voco --cancel
wait_for idle
voco --quit
wait "$pid"
kill "$fixture"
for tab in history corrections writing models about annotation tts voice basic apps translation rules recording privacy shelf; do
  voco "--tab=$tab" --theme=dark &
  pid=$!
  sleep .6
  wait_for idle
  sleep .5
  import -window root "$tab.png"
  voco --quit
  wait "$pid"
done
echo '检查后台启动'
timeout -k 2 30 voco --background &
pid=$!
sleep 1
wait_for idle
sleep 1
echo '检查后台 CLI'
timeout 8 voco-cli status --json | python3 -c 'import json,sys; assert json.load(sys.stdin)["writable"]'
if xdotool search --onlyvisible --name '^Voco$'; then exit 1; fi
echo 'PASS agent access in background'
timeout 5 voco
timeout 5 xdotool search --sync --onlyvisible --name '^Voco$'
echo 'PASS restored settings'
timeout 5 voco --quit
wait "$pid"
echo 'X11 passed'
weston --backend=x11-backend.so --width=1024 --height=720 --use-pixman --socket=voco-test --idle-time=0 --log=weston.log &
server=$!
sleep 2
export GDK_BACKEND=wayland WAYLAND_DISPLAY=voco-test
host_display=$DISPLAY
unset DISPLAY
voco &
pid=$!
sleep 1
wait_for idle
kill -0 "$pid"
voco --toggle
speak
voco --toggle
wait_for idle
# 等待第三次听写解锁图标的提示结束，核对待复制正文仍在。
sleep 3
DISPLAY="$host_display" import -window root wayland.png
voco --quit
wait "$pid"
kill "$server"
echo 'Wayland passed'
