# Voco · 全局语音输入法

Blood 0.0.30 + ui.app + Objective-C/C + TinyASR + Pokka 1.0.8 + 可选 NeuTTS 2.0.1。
Mac 构建支持 arm64 和 x86_64。两版均含 Pokka。Apple Silicon 默认加入 NeuTTS。
Windows 仅覆盖设置布局和快捷键约束。

## 模块

- [src](src/AGENTS.md) 定义设置、状态、配置和服务。
- [Native](Native/AGENTS.md) 监听系统事件，执行录音、朗读、粘贴与屏幕标注。
- [assets](assets/AGENTS.md) 保存图标、二维码和语音检测模型。
- [docs](docs/AGENTS.md) 保存设计依据和产品文档。
- [packaging](packaging/AGENTS.md) 生成本地签名 DMG。
- [tests](tests/AGENTS.md) 覆盖朗读、云端识别协议、收纳、标注与剪贴板交互。
- [.github](.github/AGENTS.md) 提供问题模板和 Intel 验包流程。

## 构建边界

- package.blood 声明入口、能力和 macOS 链接依赖。
- package.lock 固定包依赖。
- Info.plist 定义 macOS 包信息和权限说明。
- test.sh 依次执行检查、测试和 lint。
- build.sh 组装资源，调用 local-sign.sh 签名。
- README.md 说明使用和构建方式。
- CONTRIBUTING.md 说明贡献流程。LICENSE 为 AGPL-3.0-only。原始组件保留各自许可。

视图读取 AppState 并发送 Msg。
系统操作留给运行时。设置窗口不持有麦克风。
仅在设置窗口打开时显示 Dock 和 ⌘ Tab 入口。
收纳篮由 Blood 维护。主动收纳的内容单独落盘。
写作工具保存短语、应用规则和项目词典。
翻译输入按本次目标生成译文。选中翻译先预览。
续改只覆盖已核验的上一句。重贴使用现有终稿。
普通听写先整理，再向输入框和历史交付同一稿。
最近输入和待重试录音默认随退出清除。
用户开启保留后，原生层写入本机恢复目录。
Blood 保存默认去向和收纳篮显隐偏好。
AppKit 单按 Tab 收纳本句。标注不占用 Tab。
语音标注键单独启停录音。第二次按下时定位。
已有标注时，空闲连按两次左 Option 清屏。
左 Option 用于普通听写时，听写优先。
标注仅驻留内存。识别回调携带会话编号。
双击保存标注时对比文字。最近输入保留原转写。
原输入框和标注共用短词纠错。词对单独保存在本机。
本机工具的测试与听写使用独立进程。
Antigravity 按需读取可用模型和思考深度。
Blood 选择识别服务和模型。原生层异步提交音频。
全局朗读默认 ⌥ R。设置窗口录入自定义组合键。
全局朗读优先使用选文。空选区读最近终稿。
朗读选文留在原生层。Blood 只传备用文本与配置。
主动翻译时，Blood 将选文发给所选文本 API。
默认本机朗读。用户明确启用后才外发正文。
播放器与听写共用浮窗。开始录音先取消播放。
密钥只进钥匙串。配置文件只保存非密钥字段。

[PROTOCOL]: Update this header on change, then check AGENTS.md
