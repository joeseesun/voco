# Native/linux/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- README.md 说明两种桌面的安装、快捷键与交付差异。
- package.blood 独立构建 Blood 静态库。打包时复用 src/core.blood。
- dictation.blood 接收 UTF-8 原稿和词典，校验词对，生成终稿。
- main.cpp 按窗口类发送终端或普通粘贴键。持久化更新偏好并定时检查。用 GTK3 和会话总线承接窗口及桌面快捷键。仅在原窗口仍聚焦时交付。
- update.py 修复更新残包。选择当前用户的已验证版本。独立进程核验签名和完整包。
- audio.hpp 在工作线程接收 PulseAudio 音频，复用 SenseVoice 离线识别器。

[PROTOCOL]: Update this header on change, then check AGENTS.md
