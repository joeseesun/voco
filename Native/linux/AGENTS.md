# Native/linux/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- README.md 说明两种桌面的安装、快捷键与交付差异。
- package.blood 独立构建 Blood 动态库。打包时复用 src/core.blood。
- dictation.blood 接收 UTF-8 原稿和词典，校验词对，生成终稿。
- fonts.conf 为 Blood 指定可显示中文的默认字形。
- launcher.cpp 转发命令，配置 XDG 目录。启动共享 Blood 桌面。
- host.c 将可执行文件内的 Blood 投递和显示函数传给桌面桥。
- runtime.hpp 声明设置窗口显示入口。在 Blood 主循环交换事件与服务返回值。
- main.cpp 后台启动后定期唤醒主循环。显示窗口或退出时停止唤醒。按窗口类发送终端或普通粘贴键。管理听写、标注、滚动预览浮窗、设备与快捷键。
- services.cpp 使用独立任务连接文本服务、朗读和更新。
- system.cpp 重新打开后台启动的设置窗口。对接系统凭据、文件、设备、剪贴板和 48 像素应用图标。
- update.py 修复更新残包。选择当前用户的已验证版本。独立进程核验签名和完整包。
- audio.hpp 在工作线程接收 PulseAudio 音频，复用 SenseVoice 离线识别器。

[PROTOCOL]: Update this header on change, then check AGENTS.md
