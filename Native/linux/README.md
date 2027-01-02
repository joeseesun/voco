# Voco Linux

支持 Ubuntu 24.04 x86_64 桌面。麦克风使用 PulseAudio 或 PipeWire 的 PulseAudio 兼容服务。离线听写无需账号。Linux 与 Mac、Windows 共用 Blood 设置窗口、浅色和深色主题。

## 安装

- 在下载目录执行 `sudo apt install ./Voco-1.1.5-linux-x64.deb`，从应用菜单打开 Voco。
- 使用便携版时，先运行 `sudo apt install python3 curl openssl ca-certificates libgtk-3-0t64 libxtst6 libsecret-1-0 libcurl4t64 libxcb-randr0 libxkbcommon0 libwayland-client0 libvulkan1 mesa-vulkan-drivers pulseaudio-utils fonts-noto-cjk espeak-ng`。将整个压缩包解压到可执行的目录，进入 voco 目录后运行 `./voco`。保留同目录的库、字体配置和模型。

## 第一次听写

- 点「开始听写」，说完再点一次。前 27 秒更新预览，最长录音 5 分钟。长录音结束后分段转写。点「记录与收纳」可查看最近输入或切换到收纳篮。
- X11 下让 Voco 保持运行。把光标放入输入框，按 Ctrl + Alt + 空格开始，再按一次结束。按 Esc 取消。自动粘贴会使用剪贴板并向原窗口发送 Ctrl + V。切换窗口后改为手动复制。同一窗口换输入框无法区分。Herdr、GNOME 终端、Konsole、Ghostty 等终端使用 Ctrl + Shift + V，只自动粘贴单行。
- X11 下按 Ctrl + Alt + M 说出修改意见，把指针移到目标位置，再按一次留下标注。单击标注复制文字。可在「语音标注」清除标注。
- Wayland 和快捷键冲突时，可在系统键盘设置里把快捷键绑定到 `voco --toggle`、`voco --cancel` 和 `voco --annotate`。便携版使用完整路径。Wayland 需要手动复制文字，无法全局定位标注或按前台窗口选择规则。
- 默认本机识别使用随包安装的 SenseVoice。朗读使用 eSpeak NG。云端转写支持 OpenAI 兼容接口。写作、翻译和 AI 学词需配置文本服务。启用在线功能会把相应录音或文字发给所选服务。密钥使用桌面密钥环。
- 在「词典与纠错」添加词对，例如「维可 → Voco」。明确的词对可用于预览。设置保存在 `$XDG_CONFIG_HOME/Voco`，默认为 `~/.config/Voco`。默认退出时清除最近输入。主动收纳的文字单独保存。系统独立管理剪贴板。
- 支持 `voco --status` 和 `voco --quit`。离线文件转写用 `voco --transcribe sample.wav`，输入为 16 kHz、单声道、16 位 PCM WAV。

## 更新

安装包和便携版默认启动时及每 6 小时检查更新。在「关于 Voco」可检查更新或关闭自动更新。检查与下载不发送听写或词典。通过发布者签名、平台、版本、完整包大小和 SHA-256 验证后，下次启动使用用户数据目录中的新版。原安装目录保持不变。

发布时对验收过的两个包和对应摘要执行 `python3 packaging/sign-windows.py <目录> <版本> --linux`。将生成的 `Voco-linux-x64.json` 与包一起放入同版本的 Linux Release。不要上传私钥。
