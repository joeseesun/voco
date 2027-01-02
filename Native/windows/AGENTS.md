# Native/windows/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- voco.cpp 编译单元。实现 Blood ABI、状态位、事件队列和任务回收。关闭学习时清除观察范围。
- system.hpp 从 Windows 凭据管理器、WIC 和文件系统读取数据。按剪贴板版本复制。保存收纳与恢复文件。导出 Markdown 与 PDF。
- services.hpp 按票据交还界面查询。用 WinHTTP 执行用户选择的文本和转写请求。
- reading.hpp 注册朗读键。按段控制系统语音和九种云端服务。
- tiny.hpp 校验 TinyASR 模型。Rust C 接口读取 VAD、常用词和音频。
- models.hpp 校验 Whisper 归档。向用户目录安装两个档位。
- updater.hpp 复核发布者签名。优先复用模型。退出前核验安装目录和文件。
- process.hpp 支持取消更新下载。仅直接启动绝对路径的 EXE。限制子进程、时间和输出。
- speech.hpp 词对只匹配原文。用 WinMM 录制 PCM。由本机引擎或已选云服务转写。按录音开始时的模式阻止离线请求外发。核对会话后交付。
- shelf.hpp 显示可移位的浮窗。只绘制可见行。OLE 拖出不动剪贴板。
- revision.hpp 校验短词。忽略中英文间空格和句末标点。过滤拼音。删除最新记录时重置重贴和录音。仅核验原编辑框的本句范围。稳定改词后回传词对。
- annotations.hpp 保存每条标注的落点和颜色。编辑后只传短词对。
- desktop.hpp 绑定 Blood 窗口。显示托盘、标注和浮窗。语音改写要求选文。核对焦点后调用原生编辑框接口或发送 Unicode。

[PROTOCOL]: Update this header on change, then check AGENTS.md
