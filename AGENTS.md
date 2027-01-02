# Voco · 全局语音输入法

Blood 0.0.30 + ui.app + Objective-C/C + TinyASR + Pokka 1.0.8 + 可选 NeuTTS 2.0.1。
Mac 构建支持 arm64 和 x86_64。公开包只含 Pokka 本机朗读库。Apple Silicon 本机构建可加入 NeuTTS。
Windows x64 用 C++17 实现 Blood 原生桥。WinMM 录音，SenseVoice、TinyASR 和 Whisper 离线转写。SAPI 与已启用的云服务按段朗读。

## 模块

- [src](src/AGENTS.md) 定义设置、状态、配置和服务。
- [Native](Native/AGENTS.md) 监听系统事件，执行录音、朗读、粘贴与屏幕标注。
- [assets](assets/AGENTS.md) 保存图标、二维码、听写提示音和语音检测模型。
- [docs](docs/AGENTS.md) 保存设计依据和产品文档。
- [packaging](packaging/AGENTS.md) 生成签名 DMG 和 Windows 程序。
- [tests](tests/AGENTS.md) 覆盖朗读、云端识别协议、收纳、标注与剪贴板交互。
- [website](website/AGENTS.md) 生成官网和实机演示。按平台同步 GitHub 正式安装包。
- [.github](.github/AGENTS.md) 提供问题模板、Windows 构建和 Intel 验包流程。

## 构建边界

- package.blood 从 src 加载 Blood 源码。声明入口、能力和双平台链接依赖。
- package.lock 固定包依赖。
- Info.plist 定义 macOS 包信息和权限说明。
- test.sh 依次执行检查、测试和 lint。
- build.sh 用 uv 提取 16 kHz 检测分支。组装后调用 local-sign.sh 签名。
- README.md 说明使用和构建方式。
- CONTRIBUTING.md 说明贡献流程。LICENSE 为 AGPL-3.0-only。原始组件保留各自许可。

视图读取 AppState 并发送 Msg。
新配置只演示语音输入、鼠标输入、语音标注。
关于页的完整教程先演示选中改写。
更多应用使用本地图标。点击后才打开官网或源码。
教程只播放示例。整篮拖放与全部复制按收纳顺序分段。
系统操作留给运行时。设置窗口不持有麦克风。
默认键盘听写。鼠标录音需主动开启。
听写提示音默认使用水泡。试听和实际录音共用音量。
已有配置时，--background 直接创建隐藏窗口。
仅在设置窗口打开时显示 Dock 和 ⌘ Tab 入口。
收纳篮由 Blood 维护。主动收纳的内容单独落盘。
收纳篮单屏直接排版。长列表复用可见行。切换置顶保留滚动位置。
写作工具保存短语、应用规则和项目词典。
翻译输入按本次目标生成译文。选中翻译先预览。
续改只覆盖已核验的上一句。重贴使用现有终稿。
普通听写先整理，再向输入框和历史交付同一稿。
最近输入和待重试录音默认随退出清除。
多选只保存在内存。全选只作用于当前结果。
两端按列表顺序导出 Markdown 或 PDF。Windows PDF 使用系统打印机。
导出成功后可打开文件或所在文件夹。
用户开启保留后，原生层写入本机恢复目录。
Blood 保存默认去向和收纳篮显隐偏好。
AppKit 保存拖动位置。常显与自动隐藏共用每屏右侧全高 36 点。沿边停留可重新定位。单击才展开。
AppKit 单按 Tab 收纳本句。标注不占用 Tab。
语音标注键单独启停录音。第二次按下时定位。
已有标注时，空闲连按两次左 Option 清屏。
当前桌面有标注时，空闲连按两次右 Option 复制截图。
ScreenCaptureKit 只截标注所在屏。文字和箭头单独合成。
左 Option 用于普通听写时，听写优先。
标注仅驻留内存。识别回调携带会话编号。
双击保存标注时对比文字。最近输入保留原转写。
原输入框和标注共用短词纠错。词对单独保存在本机。
本机工具的测试与听写使用独立进程。
工具页按并发上限异步读取版本。
测试连接只读草稿。保存才写入密钥。
润色和翻译使用独立请求编号。
等待期间复制了新内容时保留剪贴板。
设置轮询仅在队列非空时读取事件。
同一模型连续上报进度时只保留末次。
每段录音独占音频转换器。
外部识别在后台使用单次私有目录。
Antigravity 按需读取可用模型和思考深度。
Windows 校验更新清单签名。默认后台下载，退出安装。
Windows 预装 SenseVoice Small。Mac 首次启动后台下载。
下载期间默认使用 Apple 听写。
模型与词表校验后存入应用支持目录。
升级复用同一份模型。
Blood 选择识别服务和模型。原生层异步提交音频。
Windows 朗读默认 Alt + R。Mac 全局朗读默认 ⌥ R。设置窗口录入自定义组合键。
全局朗读优先使用选文。空选区读最近终稿。
朗读选文留在原生层。Blood 只传备用文本与配置。
主动翻译时，Blood 将选文发给所选文本 API。
默认本机朗读。用户明确启用后才外发正文。
选配 NeuTTS 时从模型包复用词典和音色。
NeuTTS 优先使用 GitHub Releases。失败时尝试 Sip 备用源。
旧版仅有权重时，离线升级包提供内置资源。
播放器与听写共用浮窗。开始录音先取消播放。
密钥只进 macOS 钥匙串或 Windows 凭据管理器。配置文件只保存非密钥字段。

标准 Mac 包使用 Sparkle 2.10.1。两种架构独立验签和更新。
本机 NeuTTS 定制包不加入标准版更新渠道。

[PROTOCOL]: Update this header on change, then check AGENTS.md
