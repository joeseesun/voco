# packaging/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- linux.sh 构建 Blood 桌面与 wgpu。安装启动器与公钥。校验编译器、推理库和模型。生成 deb 与便携包。
- windows-public.pem 发布者的 RSA 公钥。Windows 与 Linux 按平台验签。
- sign-windows.py --linux 单独签署 Linux 清单。在发布机复核两个安装包，再签署更新清单。私钥在用户目录。
- windows.iss 升级时移除已改名的旧许可文件。增量包复用已校验的识别模型与词表。完整包将 x64 应用、动态库与模型封装为当前用户的安装包。
- windows.ps1 纯测试使用 Blood VM。原生测试使用构建目录中的 DLL。静态链接本机传输库，随包提供 voco-cli.exe。校验 Blood、Sherpa ONNX 和 zlib。构建 TinyASR DLL。用已发布的 1.1.5 核验增量还原。隔离测试目录和安装目录。生成 Windows 安装包与摘要。
- background.swift 用 AppKit 绘制灰阶纸雕、文字和声波。
- layout.py 指定 ULMO 压缩。将图标与快捷方式对齐到背景。
- vad.py 从固定 Silero 图导出 16 kHz 分支。校验 ONNX 结构。
- check_integration.py 核对分支、工作树与归档。日用构建复核远程和已装提交。
- check_mac_identity.py 校验源配置与 Mac 成品的应用名、标识符、可执行文件、图标读取权限和本地化权限说明。
- make-dmg.sh 合并两套分辨率，生成、签名并校验磁盘映像。

画布为 680 × 424 点。窗口为 Finder 栏位留出 60 点。
窗口只放应用与指向 /Applications 的符号链接。

- sparkle.sh 所有 Mac 包共用签名源。定制包避开标准差分。按 SHA-256 校验 Sparkle 2.10.1。配置架构专用地址与公钥。
- appcast.py 排除本机朗读插件。验证公证包和差分还原。按架构签名并生成 XML。

[PROTOCOL]: Update this header on change, then check AGENTS.md
