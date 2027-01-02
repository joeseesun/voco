# Native/windows/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- voco.cpp 编译单元。实现 Blood ABI、状态位、事件队列和任务回收。
- system.hpp 从 Windows 凭据管理器、WIC 和文件系统读取数据。保存收纳与恢复文件。导出 Markdown 与 PDF。
- services.hpp 用 WinHTTP 执行用户选择的请求。用 SAPI 离线朗读。
- speech.hpp 用 WinMM 录制 PCM。由 Sherpa ONNX 或已选云服务转写。核对会话后交付。
- desktop.hpp 绑定 Blood 窗口。显示托盘、标注和浮窗。核对焦点后调用原生编辑框接口或发送 Unicode。

[PROTOCOL]: Update this header on change, then check AGENTS.md
