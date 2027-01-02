# Voco · 全局语音输入法

Blood 0.0.30 + ui.app + Objective-C/C + TinyASR + Pokka 1.0.8 + 可选 NeuTTS 2.0.1。
Mac 构建支持 arm64 和 x86_64。公开包只含 Pokka 本机朗读库。Apple Silicon 本机构建可加入 NeuTTS。
Windows x64 用 C++17 实现 Blood 原生桥。WinMM 录音，SenseVoice、TinyASR 和 Whisper 离线转写。SAPI 与已启用的云服务按段朗读。

## 多任务并行开发

Voco 的集成主干是 `joeseesun/voco` 的 `main`。
每个任务从最新远程主干开始。发布标签用于复现已发版本。
旧目录和派生仓库仅提供历史参照或待迁移补丁。

1. 开工先核对远程地址和默认分支。执行 `git fetch origin main --tags`。
   检查 `git status -sb`、`git worktree list`、主干差异和进行中的 PR。
   记录起点提交。远程不可达时说明基线的时效。
2. 每个任务独占短期分支和工作目录。
   用 `git worktree add -b feat/<任务> ../voco-<任务> origin/main`。
   多个任务改同一处时，先约定边界和合并顺序。
   依赖其他任务时，等前置 PR 合入再同步验证。
3. 在任务分支做小提交。获授权后及时推送并开 PR。
   合并前重新获取主干。主干变化时先同步，检查差异并重跑测试。
   共享分支保留他人的提交。禁止强推主干。
4. Mac 运行 `bash test.sh` 和受影响的离屏测试。
   标注截图用 `VOCO_SHOT_OFFSCREEN=1 bash tests/shelf.sh`。
   共享界面还要检查 Windows 布局。核对 CI 对应的提交和平台。
   未触发的检查标为未运行。
5. 合并获授权后按顺序逐个合入。合并前核对目标主干和已测 PR 提交。
   合并后重新获取远端，核验提交或等效补丁。检查主干 CI。
   仅在本地主干干净且空闲时用 `git merge --ff-only origin/main` 更新。
6. 日用安装和发布分别授权。两者都从干净且可追溯的提交构建。
   覆盖前复核远端主干、已装版本、构建选项及日用补丁，避免回退。
   同时只允许一个任务替换日用应用。先备份，后验签和核对运行路径。
   记录提交、包版本与校验值。区分本机测试、主干合并和公开发布。
7. 收尾检查占用、未跟踪文件和构建产物。保留交付物。
   核验合并或归档后，清理本任务的工作目录和分支。
   保留其他任务的改动、活跃工作目录与共享缓存。

## 防止跨线程遗漏

- 合并前、合并后和替换前都核对。先执行 `git fetch origin --prune --tags` 和 `gh pr list`。
- 执行 `python3 packaging/check_integration.py HEAD`。合并后对 `origin/main` 再跑一次。
- 对照本地分支、远程跟踪分支、归档和工作树。逐项说明未包含的功能。归档只保留代码，不代表合入。
- 全量合并时加 `--require-all`。有待核对项时先说明去向。不得为消除提示合入无关任务或删除归档。
- 补丁等效只代表历史中有相同变更。检查后续改动，再运行功能回归。
- 日用构建设置 `VOCO_DAILY=1`，沿用当前朗读库选项。脚本在构建前和签名前核对主干与日用提交。
- 旧包无来源字段时，用 `VOCO_INSTALLED_BUILD` 指定含 Voco.app 和 commit.txt 的原构建目录。
- 取得日用安装锁后，替换前再跑 `python3 packaging/check_integration.py --daily`。
- 替换后核对签名包内 VocoSourceCommit、运行路径和文件摘要。交付前再次核对，报告与主干的差异。

## 模块

- [src](src/AGENTS.md) 定义设置、状态、配置和服务。
- [Native](Native/AGENTS.md) 监听系统事件，执行录音、朗读、粘贴与屏幕标注。
- [Native/Palette](Native/Palette/AGENTS.md) 是可选的 macOS 面板输入源。随主包签名。用户从菜单安装。它与原键盘共存。诊断版将投递阶段和结果写入 ~/Library/Logs/voco-palette.log，不保存正文。
- [assets](assets/AGENTS.md) 保存图标、二维码、听写提示音和语音检测模型。
- [docs](docs/AGENTS.md) 保存设计依据和产品文档。
- [packaging](packaging/AGENTS.md) 生成签名 DMG 和 Windows 程序。
- [tests](tests/AGENTS.md) 覆盖朗读、云端识别协议、收纳、标注与剪贴板交互。
- [website](website/AGENTS.md) 生成官网和实机演示。按平台同步 GitHub 正式安装包。
- [.github](.github/AGENTS.md) 提供问题模板、Windows 构建和 Intel 验包流程。

## 构建边界

- package.blood 从 src 加载 Blood 源码。声明入口、能力和双平台链接依赖。
- package.lock 固定包依赖。
- Info.plist 定义 macOS 包信息和权限说明。测试和签名前核验 Voco 身份。
- test.sh 检查归档与 Windows 修饰键，再执行 Blood 检查、测试和 lint。
- build.sh 日用构建写入来源提交。用 uv 提取 16 kHz 检测分支。嵌入对应架构的面板。local-sign.sh 从内到外签名。
- README.md 说明使用和构建方式。
- CONTRIBUTING.md 说明贡献流程。LICENSE 为 AGPL-3.0-only。原始组件保留各自许可。

视图读取 AppState 并发送 Msg。
新配置只演示语音输入、鼠标输入、语音标注。
关于页的完整教程先演示选中改写。
更多应用使用本地图标。点击后才打开官网或源码。
教程只播放示例。整篮拖放与全部复制按收纳顺序分段。
系统操作留给运行时。设置窗口不持有麦克风。
Mac 新用户默认单击右 Option 开始听写，再按一次结束。
保留长按听写和用户自选的按键模式。鼠标录音需主动开启。
听写提示音默认使用水泡。试听和实际录音共用音量。
已有配置时，--background 直接创建隐藏窗口。
本机后台启动用 `open -g /Applications/Voco.app --args --background`。
收纳入口和展开面板独立于应用的隐藏状态。
仅在设置窗口打开时显示 Dock 和 ⌘ Tab 入口。
侧栏收纳篮进入设置和内容页。页内按钮打开桌面浮窗。
收纳篮由 Blood 维护。主动收纳的内容单独落盘。
收纳篮单屏直接排版。长列表复用可见行。切换置顶保留滚动位置。
写作工具保存短语、应用规则和项目词典。
翻译输入按本次目标生成译文。选中翻译先预览。
语音改写只使用选文。Mac 使用听写键。Windows 使用 Ctrl + Alt + E。
重贴使用现有终稿。
普通听写先整理，再向输入框和历史交付同一稿。
最近输入和待重试录音默认随退出清除。
多选只保存在内存。全选只作用于当前结果。
单条和批量删除同时移除原文与终稿。保留待重试录音。
两端按列表顺序导出 Markdown 或 PDF。Windows PDF 使用系统打印机。
导出成功后可打开文件或所在文件夹。
用户开启保留后，原生层写入本机恢复目录。
Blood 保存默认去向和收纳篮显隐偏好。
收纳篮默认在可用区右侧居中。AppKit 保存跨屏拖动位置。
常显与自动隐藏共用每屏右缘中间 50%，宽 36 点。
停留只临时移动入口。单击才展开。
菜单展开或收纳篮交互时，⌘, 打开设置。切换应用后置顶不占用快捷键。
AppKit 单按 Tab 收纳本句。标注不占用 Tab。
自动隐藏时也显示收纳结果。保存成功后显示数量和回弹。
语音标注键单独启停录音。第二次按下时定位。
听写、标注、清屏和截图可独立配置或关闭。
Mac 默认右 Option 听写，左 Option 标注。
Windows 默认右 Ctrl 听写，左 Ctrl 标注。
有标注且空闲时，默认双击左侧键清屏，右侧键复制标注所在整屏。
同键允许单按与双击。相同手势不能重复绑定。
Mac 通过 ScreenCaptureKit 取底图，单独合成文字和箭头。
缺少录屏权限时请求授权。未获授权则打开录屏设置。
Windows 使用 WM_INPUT 区分左右键，使用 GDI 复制标注所在屏。
标注仅驻留内存。识别回调携带会话编号。
双击保存标注时对比文字。最近输入保留原转写。
原输入框和标注共用短词纠错。词对单独保存在本机。
侧栏纠错词对页支持单组添加、批量粘贴、搜索、编辑和移除。
最近输入在副本中选词。手动词对优先。关闭自动学习仍应用手动词对。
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
