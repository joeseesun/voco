# packaging/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- windows.iss 将 x64 应用、动态库与模型封装为当前用户的安装包。
- windows.ps1 校验 Blood、Sherpa ONNX 和 zlib。构建 TinyASR DLL。隔离测试目录和安装目录。生成 Windows 安装包与摘要。
- background.swift 用 AppKit 绘制灰阶纸雕、文字和声波。
- layout.py 指定 ULMO 压缩。将图标与快捷方式对齐到背景。
- vad.py 从固定 Silero 图导出 16 kHz 分支。校验 ONNX 结构。
- make-dmg.sh 合并两套分辨率，生成、签名并校验磁盘映像。

画布为 680 × 424 点。窗口为 Finder 栏位留出 60 点。
窗口只放应用与指向 /Applications 的符号链接。

[PROTOCOL]: Update this header on change, then check AGENTS.md
