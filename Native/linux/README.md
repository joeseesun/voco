# Voco Linux

适用 Ubuntu 24.04 x86_64 桌面。使用 PulseAudio 或 PipeWire 的 PulseAudio 兼容服务。无需账号或在线模型。

- 安装包用 `sudo apt install ./Voco-1.1.5-linux-x64.deb` 安装，在应用菜单打开 Voco。
- 便携版先安装 `sudo apt install libgtk-3-0t64 libxtst6 pulseaudio-utils fonts-noto-cjk`，解压后在 voco 目录执行 `./voco`。请保留同目录的动态库和模型。
- 点击「开始听写」，说完再点一次。前 27 秒更新预览，最长录音 5 分钟。长录音结束后分段转写。
- 在 X11 下让 Voco 保持运行。光标放进目标输入框，按 Ctrl + Alt + 空格开始，再按一次结束。默认把文字放入剪贴板，并在原窗口仍聚焦时发送 Ctrl + V。同一窗口换输入框无法区分。可在「词典与设置」关闭自动粘贴。终端等不支持 Ctrl + V 的应用请自行粘贴。
- 在 Wayland 下或快捷键冲突时，在桌面设置中把快捷键绑定到 `voco --toggle`。便携版请用完整路径。Wayland 下在窗口复制结果。可另设 `voco --cancel` 取消听写。
- 词典里每行写一组，如「维可 → Voco」。保存后在预览和终稿都生效。设置保存在 `$XDG_CONFIG_HOME/voco/linux.ini`，默认目录为 `~/.config`。
- 录音仅在内存处理。最多保留 50 条，连续重复的结果只记一次，退出清空。剪贴板内容由系统管理。关闭窗口退出应用。
- 命令行可运行 `voco --background`、`voco --status`、`voco --quit`。离线文件转写用 `voco --transcribe sample.wav`，输入为 16 kHz、单声道、16 位 PCM WAV。
- 首版专注离线听写，不含在线 AI 学词、翻译、朗读、标注和应用内更新。后续版本请从官网下载安装。

[下载与更新](https://voco.qiaomu.ai/) · [源码与反馈](https://github.com/joeseesun/voco) · [许可和模型来源](https://github.com/joeseesun/voco/tree/linux-v1.1.5/Native/Notices)
