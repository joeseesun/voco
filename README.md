# Voco

Mac 按住右 Option，Windows 按住右 Ctrl，说完松开后，Voco 把整理好的文字送到光标处。说到一半想留作笔记，按 Tab 就能把这一句放进收纳篮。

[官网](https://voco.qiaomu.ai/) · [下载安装包](https://voco.qiaomu.ai/#download) · [反馈问题](https://github.com/joeseesun/voco/issues) · [AGPL-3.0](LICENSE)

## Windows 10 / 11 x64

1. 从[官网](https://voco.qiaomu.ai/#download)下载 Windows 安装程序。首次发布的 EXE 未做 Authenticode 签名。可用 PowerShell 的 `Get-FileHash` 与发布页的 SHA-256 核对。
2. 安装后允许桌面应用访问麦克风。打开记事本，按住 **右 Ctrl** 说话，松开后检查文字。也可以短按开始，再按一次结束。Esc 取消。
3. 关闭设置窗口后，Voco 留在系统托盘。单击 V 图标回到设置，右键可以暂停、打开收纳篮或退出。

SenseVoice Small 和词表随包提供。普通听写可离线使用。支持鼠标听写、Tab 单句收纳、连续收纳、点击输入、语音标注、快捷短语、项目词典、常用词替换、最近输入和 Markdown 导出。PDF 需要 Microsoft Print to PDF。焦点变化时请从「最近输入」复制终稿。

| 操作 | 按键与设置 |
| --- | --- |
| 标注 | 在「输入方式」里选择另一个 Ctrl。按一下说话，再按一次定位。右键标注可复制、删除或清屏。 |
| 朗读 | Alt + R 朗读选区，再按停止。无法读取选区时读最近一句。使用 Windows 系统默认语音。 |
| 选中改写 | 在「输入方式 → 写作快捷键」开启 Ctrl + Alt + E。选中文字，按一下说出要求，再按一次结束。需要应用支持 Windows UI Automation 选区。 |
| 翻译输入 | 开启 Ctrl + Alt + T 并选择目标语言。按一下说话，再按一次输入译文。 |
| 重贴 | 开启 Ctrl + Alt + V，按下组合键后点击输入框。 |

写作快捷键默认关闭。改写与翻译需要先配置文本服务，选文或转写稿会发给该服务。只有主动选择云端识别时才向所选服务发送录音。密钥进入 Windows 凭据管理器。配置和收纳在 `%LOCALAPPDATA%\Voco`。最近输入和失败录音默认仅在内存中，启用本地保留后写入 Recovery。

Windows 首版仅提供 SenseVoice 本地识别、系统离线朗读和 API 方式的 AI 服务。暂不支持 Mac 版的自动学词、云端朗读、CLI 工具、收纳篮拖放和标注编辑。鼠标与 Tab 手势不会阻止其他应用收到原按键。请优先在普通权限窗口使用，游戏、管理员窗口及特殊编辑器需单独验证。

**从源码构建**　在 Windows x64 安装 PowerShell 7、Git、LLVM、Visual Studio C++ 桌面工具、Windows SDK 和 Inno Setup 6。运行 `pwsh -File packaging/windows.ps1`。脚本校验 Blood 0.0.30、模型和识别库，执行 Blood 测试，输出到 `build/win/release`。跨进程输入与安装卸载测试只在隔离的 [Windows CI](https://github.com/joeseesun/voco/actions/workflows/windows.yml) 运行。

## Mac 安装与第一次听写

1. 在「关于本机」查看芯片。M 系列对应 arm64，Intel 对应 x86_64。请使用 macOS 15 或更新版本，只下载发布页已列出的对应安装包。
2. 打开 DMG，把 Voco 拖到「应用程序」，再从该目录启动。
3. 按提示授权麦克风、语音识别和辅助功能。在备忘录里点一下，按住右 Option 说「周四下午三点，不对，周五三点」，松开后核对结果。

![Voco 的听写键和输入方式](docs/dictate.webp)

设置窗口打开时，可以从 Dock 或用 ⌘ Tab 切回 Voco。关闭窗口后，Voco 仍在菜单栏运行。点击菜单栏的 V，选择「设置…」即可重新打开。

首次使用只播放语音输入、鼠标输入、语音标注三段短动画。随时可以跳过。打开「关于 Voco → 快速上手」重播，「完整教程」先连播选中改写，再按功能点看。左右方向键切换片段，Esc 返回。演示使用示例文字，无需开麦或跟练。

- **语音输入**　点进输入框，按住右 Option 说话，松开结束。
- **鼠标输入**　在「输入方式」开启「长按鼠标左键」。在其他应用的空白处按住左键说话。松开后，若文字跟随鼠标，单击输入框填入。想每次都自己选位置，请把「听写结束后」设为「点击粘贴」。
- **语音标注**　按一下左 Option，说「改成晚上八点」。指向海报上的 19:30，再按一下左 Option。屏幕上留下批注，海报不变。
- **选中改写**　在输入框选中文字，按住听写键说「翻成英文」「客气一点」或「缩成一句话」。使用前先配置 AI 模型，关闭连续收纳。实际改写时，Voco 会把选文和要求交给所选 AI 服务或本机工具。
- **临时收纳**　粘贴前按 Tab。拖动篮子底部的「全部复制」可把整篮文字一起放进支持文本拖放的输入框。单击同一按钮则合并复制。

打开「输入方式」后，点键盘图上的按键即可更换听写键。按住说话，松开结束。也可以在「点按开始听写」中选择按一下或连按两下开始，再按一下停止。

新用户默认使用键盘听写，保留鼠标侧键和长按左键的原有用途。可在「输入方式 → 鼠标」开启鼠标录音。已有配置保持原样。

「通用 → 听写提示音」默认使用水泡和适中音量。可选木琴、瓷铃、轻弦和经典。切换音色或音量时试听开始音，也可单独试听开始、结束和取消。录音或朗读时暂停试听。关闭提示音会保留选择。

[设计依据与验证范围](docs/settings-research.md)

在「更多应用」查看 Capwise、Rockshot、SubCast 和 Sip。点击官网或源码按钮才会打开浏览器。

## 翻译与写作

在「输入方式」中，首屏只显示普通听写和翻译输入。展开「更多快捷键」设置标注、重贴和语音修改。朗读键在「朗读」中设置。菜单栏的「写作工具」也可触发翻译、重贴和修改。

| 操作 | Mac 默认键位 | 用法 |
| --- | --- | --- |
| 普通听写 | 右 Option | 按住说，或单击开始、再按结束 |
| 翻译输入 | Shift + 右 Option | 短按组合键后说话，再按同一组合键输入译文。Esc 取消 |
| 语音标注 | 左 Option | 再按一次时定位 |
| 清空所有标注 | 连按两次左 Option | 空闲时移除屏幕上的文字和箭头 |
| 朗读 | ⌥ R | 读选文，无选文时读最近终稿 |
| 选中翻译 | ⌥ T，默认关闭 | 展开「翻译输入」开启。先看译文，可朗读、复制或替换 |
| 重新粘贴 | ⌃ ⌥ V | 向当前输入框粘贴待交付稿或最近终稿 |
| 语音修改上一句 | ⌃ ⌥ E | 输入后 30 秒内按下，说「改成三条」，再按一次结束 |

- 翻译默认输出英语。在「翻译输入」选择 12 种目标语言之一。录音中点浮窗语言，只切换这一句。失败时可复制原稿或重试。普通听写的识别语言保持不变。
- 选中翻译把外文译成简体中文，把中文译成目标语言。目标已是中文时，中文译成英语。无选文时不读取历史。选文翻译不写最近输入。翻译只在用户明确调用时读取选区。
- 替换与连续编辑依赖应用支持 macOS 辅助功能文字范围。焦点、内容、范围或光标改变时不覆盖原文。改写完成时若无法替换，请从「最近输入」复制。终端不启用连续编辑。重新绑定的朗读键与新增字母组合键相同时，朗读优先。

<details>
<summary>查看翻译输入和项目词典</summary>

![按键翻译与目标语言](docs/translate.webp)
![设置项目词典里的专有名词](docs/dictionary.webp)

</details>

打开「写作工具」设置个人偏好。

- **快捷短语**　添加「我的邮箱」和对应地址。整句说出才展开，包含这个词的长句保持原样。展开在本机完成，按普通终稿写入历史或收纳篮。
- **项目词典**　给词典起名，例如「工作聊天」。听写常把「微信」写成「威信」，就在「识别成了」填「威信」，在「改成」填「微信」。英文拼写可填 `GitHub，iPhone`，按指定大小写输入。两种用法任选一种或同时填写，合计最多 60 条。保存后点「使用」启用词典。名称不会自动关联应用。
- **应用规则**　选择应用后，可指定语言、简洁或正式文体、要点列表和项目词典。按录音开始时的应用标识匹配。绑定词典优先于当前项目，主动翻译优先于应用语言。
- **数据范围**　写作设置单独保存在 `~/Library/Application Support/Voco/writing.json`，本机明文、权限 0600。请勿填写密钥。翻译、指定输出语言和文体会把本次文字提交给「AI 模型」选择的文本 API，可用本机服务。此路径不调用命令行 Agent。连续编辑沿用选区改写的 AI 配置，将上一句和口述要求交给当前模型。

## 听写整理和找回

- 「通用 → 自动整理口述内容」默认开启，沿用原去口癖开关。可处理时间、金额和收件人等明确改口，合并相邻重复，按“第一、第二”分行。例子如“周四下午三点，不对，周五三点”会整理成“周五下午三点”。没有明确替换关系时保留原话。
- 「语音识别 → 用 AI 调整标点」默认关闭。开启后，普通长句会发给当前 API 模型断句。代码场景、短句、本机命令行工具和超长文本跳过精校。四秒超时、接口失败或校验发现文字改变时，使用本地稿。
- 自动粘贴前再次核对进程、窗口和输入框。目标改变或无法确认时，点选输入框粘贴。「最近输入」可复制终稿，内容有变化时还可「复制识别原文」。
- 单次录音满十分钟自动停录。普通听写在停录后保留待识别录音。网络失败可在「最近输入」重试最近一段，或在菜单栏「待重识别」按时间选择。重试使用当前识别设置，结果等待点击粘贴。主动取消的新录音不进入队列。
- 在「最近输入」点「多选导出」，逐条勾选或全选，再选 Markdown 或 PDF。搜索时只全选匹配结果。修改搜索词会取消已选项。按 Esc 退出多选。文件按从新到旧的顺序保留完整终稿和换行，不含识别原文或音频。清空记录不删除另存的文件。
- 导出成功后，窗口右下角会显示保存路径。点「打开文件」直接查看，或点「打开所在文件夹」定位文件。
- 默认退出后清除。开启「通用 → 本地保存输入记录」后，本机明文保存最近 50 条原文和终稿，以及待重试的 WAV。点同一行的「打开文件夹」查看 `~/Library/Application Support/Voco/Recovery`。原文和终稿在 `recent.json` 中，识别成功后移除对应的待重试录音。目录权限为 0700，文件权限为 0600。关闭时删除磁盘副本。清空最近输入会同时清除待重试录音，不清空收纳篮。

## 记住我改过的词

「语音识别 → 记住我改过的词」默认开启。听写后在原输入框把“维可”改成“Voco”，无需打开最近输入。也可双击标注，改字后按回车或点别处保存。下次听写、标注和直接收纳时会使用已学词。手动替换规则优先。

- 输入框需支持 macOS 辅助功能的文字范围查询。确认刚粘贴的文字后，最多 20 秒内核对该范围。改动稳定约一秒后判断。切换输入框、开始新听写或无法确认范围时停止。密码框、终端和选区改写不学习。
- 每次只提取一处明确的短词纠正，例如中文同音词、英文拼写或中文音译改英文专名。修改数字、改写整句、标注按 Esc 取消时跳过。长句超过 2048 个 UTF-16 单元时不学习。
- 词典只在本机保存最近 256 对词，不保存输入框内容或按键。文件为 `~/Library/Application Support/Voco/dictionary.json`，权限 0600。它独立于最近输入。点「查看」可逐条「移除」，关闭开关会暂停学习和使用已学词，保留原有词典。

## 首次使用本机听写

首次打开 Voco，后台会下载 SenseVoice Small。设置窗口顶栏显示进度。默认先用 Apple 听写，请允许麦克风和语音识别权限。模型就绪后自动加入本机精校。手动选定的 Apple、云端或其他本机服务保持不变。

优先从 [sherpa-onnx 的 GitHub 发行页](https://github.com/k2-fsa/sherpa-onnx/releases/tag/asr-models) 下载约 163 MB 的压缩包。连接失败或校验不通过时，依次尝试 HF Mirror 和 [Hugging Face](https://huggingface.co/csukuangfj/sherpa-onnx-sense-voice-zh-en-ja-ko-yue-2024-07-17) 的直链。可在「语音识别 → 离线识别」取消或重试。下载请求不包含录音和转写文字。

模型和词表约占 240 MB，保存在 `~/Library/Application Support/Voco/models/SenseVoice/`。每次启动校验 SHA-256，同一模型随应用升级继续使用。缺失或损坏时自动修复。

## 云端语音识别

打开「语音识别 → 云端识别」，选服务，粘贴 API Key，点「保存并启用」。
浏览服务时，听写继续使用当前引擎。地址与模型由 Voco 提供。
按「获取密钥」可打开对应服务的控制台。密钥保存在本机钥匙串。

- 豆包使用[豆包语音密钥](https://docs.volcengine.com/docs/doubao-voice/recording-file-recognition-lite-http?lang=zh)，账户需开通录音文件识别极速版。
- DeepSeek 优先使用语音识别密钥。留空时可沿用 AI 模型中的 DeepSeek 密钥。
- 通义千问使用百炼北京地域密钥。停录后发送给 Qwen3-ASR-Flash 识别。
- 本机识别服务连接已启动的 `http://127.0.0.1:8765/v1`，无需密钥。

## 全局朗读

在「系统设置 → 隐私与安全性 → 辅助功能」中允许 Voco。选中一段文字，按 **⌥ R** 朗读。没有选中文字时读「最近输入」第一条的终稿。再按一次或按 Esc 停止。

在「设置 → 朗读 → 朗读快捷键」点「自定义」，按下想用的组合键即可保存。支持 ⌃、⌥、⌘ 搭配字母或数字，可加 ⇧，也能录入 F1–F20。按 Esc 或切换窗口取消。点「恢复默认」回到 ⌥ R。关闭后仍可从菜单栏朗读。

若 ⌥ R 输入了 ®，先核对这里显示的快捷键和辅助功能权限。若希望保留 ®，可改用 ⌃ ⇧ R。

- 浮窗在触发时靠近指针，此后保持原位。可切换上一句、暂停和继续、下一句、语速或关闭。浮窗倍速仅对本次有效。新听写和语音标注会结束播放。
- 优先读取辅助功能选区。应用未提供时尝试临时复制并恢复剪贴板。受保护的输入框不读。选文不写入听写历史或收纳篮。超过十万 UTF-16 单元时提示分段。
- 云端朗读的「API 密钥」显示「已保存」或共享来源。点「更换」才输入新密钥，取消会丢弃草稿。DeepSeek 可沿用 AI 模型或语音识别的密钥，点「单独设置」可为朗读另存一份。移除只影响朗读专用密钥。
- Apple Silicon 和 Intel 公开版均使用 Pokka Mini。Apple Silicon 本机构建可选 NeuTTS Mini 1。两款引擎均支持中英文，纯英文句子切到英文音色。点音色试听，点「使用此音色」启用。
- 首次合成优先验证并复制 Sip 默认目录中的模型文件。没有缓存时按需获取 NeuTTS 约 95 MB 或 Pokka 约 142 MB。Voco 在 Application Support 中保存模型。此后可断网使用，不依赖 Sip 进程。
- 仅在含 NeuTTS 的本机构建中，首次启用该引擎时，Voco 优先从 [GitHub Releases](https://github.com/joeseesun/sip-models/releases/tag/neutts-2.0.1) 下载。下载或 SHA-256 校验失败时自动尝试 `sip.qiaomu.ai`。无需安装 Sip 或登录 GitHub。
- 含 NeuTTS 的本机构建默认复用 NeuTTS 模型包里的词典和音色。旧版若只缓存了权重，且 Sip 中没有这些文件，升级后首次朗读需重新下载一次约 95 MB 的模型包。需要断网升级时，可按下方说明构建内含词典和音色的本机包。
- 旧版可能因试听或全局配置而选中云服务。升级后先使用离线方案，钥匙串保留。点「保存并启用云端」后，所选服务才会收到正文。按句发送，最多预取下一句。试听只发示例。失败时显示提示，不自动切换引擎。
- 菜单栏常驻 V 图标。右下角平时是圆点，声波表示录音，三角表示朗读，双竖线表示暂停。点击菜单里的朗读命令也能启停。

## 屏幕标注

**语音标注**　单按左 Option 开始说话。把鼠标移到要标注的位置，再按一次左 Option 结束。识别完成后，箭头指向第二次按下时的位置，无需按 Tab。按 Esc 取消。此操作保留原来的听写去向。

在「输入方式 → 更多快捷键 → 语音标注」更换或关闭快捷键。如果左 Option 已用于普通听写，原绑定优先，请另选标注键。

- 红色粗体、描边和阴影用于区分标注与原文。拖动文字时，箭头仍指向第二次按标注键的位置。
- **双击标注文字**，在点到的位置改字。按回车或点别处保存，Shift + 回车换行，Esc 取消。留空保留原文。保存时可学习改正的词，箭头落点和最近输入保持不变。
- 右键选「编辑文字」可选中整段重写。也可以换色、隐藏箭头、复制或移除。下一条沿用本次选择的颜色。
- 可连续标注多处。用 ⌘⇧4 框选画面，让原界面和浮动标注一起入图。Voco 不会自动截图或发送。
- **清空所有标注**　空闲时快速连按两次左 Option。只移除标注文字和箭头，保留收纳篮和最近输入。右键标注和菜单栏仍有同名操作。
- 屏幕上已有标注时，第一次松开左 Option 后等 0.35 秒判定单按。看到录音浮窗后再说话。录音中再按标注键仍然定位。编辑文字时不触发清空。若左 Option 已用于普通听写，听写优先。

## 收纳篮

- **普通听写**　按住鼠标说话，松开后按已选的方式粘贴。标注键单独工作。旧版「屏幕标注」去向升级后恢复为「自动粘贴」。
- **只收一句**　录音时按一次 Tab，结束录音并收进篮子。识别中或等待点击粘贴时也能按 Tab。收纳跳过本句的粘贴和选区改写。下一句照常听写。
- **按键时机**　自动粘贴从停录起预留约 0.3 秒，与识别并行。文字粘贴后，Tab 交还原应用。按 Esc 取消当前听写。
- **移动位置**　拖动小篮子，或拖动展开面板的标题栏。可以跨屏移动，重启后记住位置。
- **截图时隐藏**　右键或按住 Control 点按小篮子或展开的面板，选「隐藏收纳篮」。移回原位或屏幕右边缘稍停即可唤出。移开后再次隐藏。
- **沿边唤出**　无论是否自动隐藏，在任一屏幕最右侧 36 点内稍停，小篮子就会出现在鼠标旁。沿边上下移动再停，它会移到新高度。鼠标停在小篮子上时，按钮保持原位。常显时移开会回到原位。
- **连续收纳**　在「输入方式 → 听写结束后」选择「存入收纳篮」。之后每句都进篮子。关闭篮内开关即可恢复此前的粘贴方式。
- **快速查看**　单击小篮子展开。点面板外或按 Esc 收起。点图钉可跨应用保持展开。切换置顶时保留当前阅读位置。开合动效跟随系统的「减弱动态效果」。
- **稍后再发**　最新一条排在最上面。单击正文复制，或直接拖进支持文本拖放的输入框。拖出不会移除条目，也不改系统剪贴板。「全部复制」从最早到最新，用空行分段。拖动这个按钮可按同一顺序拖出全部。
- **存储范围**　普通最近输入默认随退出清除。收纳文本单独存为本机明文 `~/Library/Application Support/Voco/shelf.json`，文件权限为 0600。可单条移除或二次确认清空。收纳与最近输入各自独立。复制会把文字写入系统剪贴板。

## 核心特性

- **菜单栏常驻**：关闭窗口自动收起到菜单栏，不退出进程；支持全局热键（右 ⌥ / 右 ⌘ / Fn，默认按一下开始听写，可改为连按两下）、左键长按（0.25s / 0.35s / 0.5s / 0.8s）、鼠标侧键或中键。录音时可自由移动鼠标，按 Esc 取消。
- **本机 AI 工具**　在「AI 模型」中点 Antigravity 右侧的「模型」，从本机 `agy models` 列出的选项里选择模型和思考深度。点「测试」只发送一条固定的测试提示，不改变默认服务。点工具名称才会切换服务。
- **修改文字**　选中文字后说出改写要求。也可在「最近输入」手动润色或翻译。需要更换服务时，在「AI 模型」中选择「AI 服务」或「本机 AI 工具」。翻译输入和自动调整标点需要使用「AI 服务」。
- **本机与云端双轨 ASR**：默认 Apple 实时听写 + SherpaONNX SenseVoiceSmall 本机精校；也支持豆包、DeepSeek、通义千问、硅基流动、Groq、OpenAI、智谱 GLM-ASR、阶跃星辰等云端服务。
- **Sip 体系模型与 Agent 配置**：支持 23 款本机 CLI Agent 自动探测、自定义路径选择、并发上限调节（1–6），以及 21 个云端/本地 LLM 预设。
- **Sip 体系 TTS 朗读**：支持 Pokka Mini、豆包、DeepSeek、通义 TTS、OpenAI、小米 MiMo、硅基流动、MiniMax、ElevenLabs 与自定义接口，点击音色即试听。
- **安全与极简**：所有 API Key 仅存 macOS 钥匙串（`ai.qiaomu.voco`），配置文件不含任何密钥。
- **可换解锁图标**：默认使用经典金属 V 图标；听写满 3 次（或点击关于页「已赞赏 · 解锁漫画 V」、连点关于页图标 5 次）即可切换漫画 V 图标。

## 构建与测试

依赖：[Blood `v0.0.30`](https://blood-lang.org/)（默认安装于 `~/.local/blood`）、Xcode、Cargo、Python 3、uv 与 macOS Apple Silicon。构建时 uv 使用 ONNX 提取 TinyASR 的 16 kHz 检测分支。

```sh
bash test.sh      # blood check && blood test && blood lint
bash build.sh     # 构建并签名 build/Voco.app
# 交叉构建 Intel 版时，先安装 Rust 对应的目标
rustup target add x86_64-apple-darwin
VOCO_ARCH=x86_64 bash build.sh build/intel
bash tests/shelf.sh  # 测试朗读、标注、收纳与听写
bash tests/sensevoice.sh # 首次下载完成后，离线验证缓存、换源和重试
bash tests/voices.sh # 构建后测试包内朗读引擎，缺少权重时下载
bash packaging/make-dmg.sh  # 需 Developer ID、Xcode 和 uv，生成 build/Voco.dmg
open build/Voco.app
```

为已缓存 NeuTTS 权重的旧版用户制作离线升级包时，运行 `VOCO_NEUTTS=1 VOCO_BUNDLE_NEUTTS=1 bash build.sh build/offline`，再运行 `bash packaging/make-dmg.sh build/offline`。两种 NeuTTS 本机构建均保留原始精度的检测权重。

## 目录结构

- `package.blood` — Blood 包清单（依赖 `ui`、`ui.app`，macOS 原生框架与 SherpaONNX 静态库）
- [src](src/AGENTS.md) — Blood 设置窗口、状态和语音服务
- [Native](Native/AGENTS.md) — Windows 与 macOS 事件、录音、粘贴、识别引擎和第三方声明
- [assets](assets/AGENTS.md) — 图标、二维码和语音检测模型

## 致谢

感谢 [talpo](https://github.com/2252scyii/talpo) 的作者和贡献者。「按住说话、松开后把文字送到输入框」的交互给了 Voco 最初的启发。Voco 沿用了部分代码，随后重写了设置与听写流程，加入了语音标注、收纳篮、项目词典和全局朗读。原有代码的 [MIT 版权与许可声明](Native/Notices/Talpo.txt) 随源码和应用一同分发。

感谢 [Blood](https://github.com/anomalyco/blood)、SherpaONNX、SenseVoice、TinyASR、Pokka、NeuTTS 和图标作者。[第三方声明](Native/Notices/Sources.txt) 列出了各组件来源。

## 许可

Voco 的代码采用 [GNU AGPL v3.0 only](LICENSE)。模型、运行库和其他第三方资源保留各自的许可。Apple Silicon 可运行 `VOCO_NEUTTS=1 bash build.sh build/local` 在本机加入 NeuTTS 2.0.1，受 [NeuTTS Open License 1.1](https://github.com/neuphonic/neutts/blob/main/LICENSE) 约束。Mac 的两个公开安装包使用 Pokka，Windows 版使用系统朗读。请勿将其他组件视为统一按 AGPL 授权。

## English

Voco runs on Windows 10/11 x64 and macOS 15 or later. On Windows, install the x64 EXE, enable microphone access and hold right Ctrl in an editor. The installer bundles SenseVoice for offline recognition. On Mac, use the menu bar icon to open settings. Hold right Option to dictate into the focused editor. Press Tab during dictation to save that sentence to the shelf. You can also translate, annotate the screen, and read selected text aloud. The built-in recognizer works offline. Cloud services send audio or text to the provider you choose.

Download the matching DMG from [Releases](https://github.com/joeseesun/voco/releases), drag Voco into Applications, then grant microphone, speech recognition and accessibility access.
