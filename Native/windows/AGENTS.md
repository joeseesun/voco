# Native/windows/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- voco.cpp 按会话持有外部识别取消标记。本句保存滑块抓取位置。本句持有分段预览与滚动位置。按听写会话隔离字幕和终稿。换键时清除待定手势。编译单元。实现 Blood ABI、状态位、事件队列和任务回收。关闭学习时清除观察范围。
- system.hpp 为本机识别选择模型和测试音频。从 Windows 凭据管理器、WIC 和文件系统读取数据。按剪贴板版本复制。保存收纳与恢复文件。导出 Markdown 与 PDF。
- services.hpp Windows 不发送录音中的预览文字。按票据交还界面查询。用 WinHTTP 执行用户选择的文本和转写请求。
- reading.hpp 注册朗读键。按段控制系统语音和九种云端服务。
- tiny.hpp 校验 TinyASR 模型。Rust C 接口读取 VAD、常用词和音频。
- models.hpp 验证本机 EXE 路径和 GGUF 文件头。校验 Whisper 归档。向用户目录安装两个档位。
- updater.hpp 复核发布者签名。优先复用模型。退出前核验安装目录和文件。
- process.hpp 支持取消更新下载。仅直接启动绝对路径的 EXE。限制子进程、时间和输出。
- recording_hud.hpp 松手保存录音条位置。屏幕断开时回到当前屏。超过八行后自动跟随。滚轮和拖动共用首行位置。录音条命中与绘制共用坐标。菜单按会话切麦，回看时固定首行。
- microphone.hpp 切换预览时重置滚轮和回看状态。可为当前流和候选流分别打开端点。按端点标识重查 WinMM 设备编号。打开后核对录音设备。菜单回传选择。
- external_asr.hpp 扫描常见目录与最近模型目录。听写和 WAV 测试共用本机程序。每次调用单独清理临时录音。
- speech.hpp 按路径复用 Whisper。取消本句时终止外部识别。终稿排版改变正文时回退到本地稿。新端点交回有效音频后接续原录音。按段累积预览。用已选端点录音。SenseVoice 在后台预览最近六秒，拒绝过期字幕。标注优先使用第二次按键时的坐标。词对只匹配原文。用 WinMM 录制 PCM。由本机引擎或已选云服务转写。按录音开始时的模式阻止离线请求外发。核对会话后交付。
- shelf.hpp 显示可移位的浮窗。只绘制可见行。OLE 拖出不动剪贴板。
- revision.hpp 校验短词。忽略中英文间空格和句末标点。过滤拼音。删除最新记录时重置重贴和录音。仅核验原编辑框的本句范围。稳定改词后回传词对。
- annotations.hpp 保存每条标注的落点和颜色。编辑后只传短词对。
- modifier_input.hpp 从 WM_INPUT 区分左右 Ctrl、Shift、Alt。检测组合键和鼠标操作。
- modifier_keys.hpp 按会话号与时间区分独按、长按与同侧双击。组合键撤销候选。
- mark_shot.hpp 只拼接可见标注所在整屏。核对剪贴板版本后交付 DIB。
- desktop.hpp 录音时分开处理浮窗移动与字幕滚动。按录音条命中区域转发设备选择和回看。设置与托盘复用设备菜单。录音浮窗分行绘制设备和字幕。注册键鼠输入并推进按键计时。绑定 Blood 窗口。显示托盘、标注和浮窗。语音改写要求选文。核对焦点后调用原生编辑框接口或发送 Unicode。

[PROTOCOL]: Update this header on change, then check AGENTS.md
