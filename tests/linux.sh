#!/usr/bin/env bash
# [INPUT]: CI 隔离的 Xvfb、Weston 和虚拟声卡，以及离线模型自带的录音。
# [OUTPUT]: 模拟 Herdr 区分文字粘贴和图片粘贴。禁用联网检查并核对两种包的程序与启动器。验证安装、两种语言、桌面快捷键、词典交付、焦点变化、取消和嵌套 Wayland 会话命令。
# [POS]: 仅限一次性 GitHub Linux runner，不操作日用桌面。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
[[ "$GITHUB_ACTIONS" = true && "$RUNNER_OS" = Linux && "$RUNNER_ENVIRONMENT" = github-hosted ]]
cd build/linux
export XDG_CONFIG_HOME="$PWD/config" XDG_RUNTIME_DIR="$(mktemp -d)"
mkdir -p portable
tar xzf release/*.tar.gz -C portable
voco --version
cmp /usr/lib/voco/voco portable/voco/voco
cmp /usr/lib/voco/voco-bin portable/voco/voco-bin
zh="$PWD/model/test_wavs/zh.wav"
voco --transcribe "$zh" | tee zh.txt
grep -P '\p{Han}' zh.txt
portable/voco/voco --transcribe model/test_wavs/en.wav | tee en.txt
grep -E '[a-zA-Z]{3}' en.txt
if voco --transcribe missing.wav; then exit 1; fi
mkdir -p "$XDG_CONFIG_HOME/voco"
printf '%s\n' '[voco]' 'terms=开饭 → 开放' 'paste=true' 'updates=false' > "$XDG_CONFIG_HOME/voco/linux.ini"
voco --transcribe "$zh" | grep -F 开放
pulseaudio --start --exit-idle-time=-1
pactl load-module module-null-sink sink_name=voco rate=16000 channels=1
export PULSE_SOURCE=voco.monitor
openbox >openbox.log 2>&1 &
sleep 1
timeout 5 voco --status | grep -x stopped
voco --background &
pid=$!
sleep 1
wait_for() {
  for _ in {1..120}; do
    if [[ "$(voco --status)" == "$1" ]]; then echo "$1"; return; fi
    sleep .12
  done
  echo "未进入 $1"
  exit 1
}
wait_for idle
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
kill -0 "$pid"
voco --toggle
speak
voco --toggle
wait_for idle
sleep .4
DISPLAY="$host_display" import -window root wayland.png
voco --quit
wait "$pid"
kill "$server"
echo 'Wayland passed'
