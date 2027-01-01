# Voco 输入设置的设计依据

用户在其他应用里说话，文字落在目标输入框。
打开设置时，用户要指定怎样触发、怎样结束和把文字送到哪里。
设置窗口不提供录音起点。首页也不展示上次说过的话。

## 反馈样本

2027 年 1 月 1 日（北京时间）用 gh issue list 抽取
[Handy](https://github.com/cjpais/Handy/issues) 和
[VoiceInk](https://github.com/Beingpax/VoiceInk/issues) 各 240 条问题。
包含开放和已关闭条目。按创建日期降序取样。
按标题做英文关键词匹配，忽略大小写，再读典型问题原文。

|标题主题|Handy|VoiceInk|合计|
|---|---:|---:|---:|
|触发键|26|15|41|
|粘贴和剪贴板|23|17|40|
|语言、翻译和词典|8|19|27|
|麦克风和输入设备|18|6|24|
|历史和恢复|11|5|16|

同一条可命中多组。样本跨平台，含缺陷、建议及重复反馈。
这些数量不能推算受影响人数或功能使用率。
Handy 最早一条在 8 月，VoiceInk 在 5 月，时间窗口也不同。
两组都截至 2026 年 12 月 31 日（UTC）。

## 关键判断

1. [VoiceInk #936](https://github.com/Beingpax/VoiceInk/issues/936) 报告修饰键误触。
   [#1022](https://github.com/Beingpax/VoiceInk/issues/1022) 报告右 Option 漏触发。
   [Wispr Flow](https://docs.wisprflow.ai/articles/3152211871/setup-guide) 区分按住和免手持。
   [Typeless](https://www.typeless.com/help/quickstart/settings) 从当前快捷键进入修改。
   Voco 直接画出左右键位，并单列持续输入的结束动作。
   键帽显示配置，不能证明系统收到全局按键。
2. [Handy #2398](https://github.com/cjpais/Handy/issues/2398) 报告鼠标打断按键听写。
   鼠标只配置按住说话和左键延时。移动指针不改变文字。
   排除设置窗口内的左键长按，减少选择文字时的误触。
   键鼠同时按下仍需设备实测。
3. [Handy #2126](https://github.com/cjpais/Handy/issues/2126) 报告粘贴缺字。
   [VoiceInk #1000](https://github.com/Beingpax/VoiceInk/issues/1000) 报告网页输入框偶发失败。
   参考 [Wispr Flow 恢复流程](https://docs.wisprflow.ai/articles/7971211038-Fix-text-not-pasting-after-dictation)
   和 [Superwhisper 历史](https://superwhisper.com/docs/get-started/history)。
   就地解释粘贴方式，并提供独立的最近输入页。
   按 [VoiceInk #911](https://github.com/Beingpax/VoiceInk/issues/911) 的需求允许直接复制。
   [Handy #2233](https://github.com/cjpais/Handy/issues/2233) 提醒删除与重试相邻会误删。
   清空需二次确认，Esc 可撤销确认。
4. [VoiceInk #876](https://github.com/Beingpax/VoiceInk/issues/876) 报告润色意外改变语言。
   翻译在「最近输入」中手动执行。浏览 API 或本机工具时保留默认服务。
   语言设置无法保证所有第三方模型都遵循提示。
5. 参考 [Apple 侧栏规范](https://developer.apple.com/design/human-interface-guidelines/sidebars)
   与 [Windows 快捷键](https://support.microsoft.com/zh-cn/accessibility/windows/keyboard-shortcuts-in-windows)。
   两端共用导航。Windows 方案先提供左右 Ctrl，避开 Alt + 空格。
   不自动将 Option 映射到 Alt 或 Alt Gr。

## 实现和验证

[Blood 0.0.30 UI](https://github.com/anomalyco/blood/blob/v0.0.30/docs/guide/ui.md)
提供 Scene、FakeShell 和 Tape。测试在真实布局上回放点击和按键。
Trigger 统一配置读写和平台约束。窗口从原生事件读取状态。
Windows 使用同一视图的预览数据，尚无 Windows 系统桥。

下一轮用相同设备比较新旧版本。分别记录换键耗时、误触次数、
无焦点粘贴时的恢复成功率，以及切换默认服务时的误操作。
验证组合键、输入法切换、多键盘布局和浏览器快捷键冲突。

## 收纳篮与安装引导

[Dropover](https://dropoverapp.com/) 把暂存物从原窗口中分离。
[Paste Stack](https://pasteapp.io/help/using-paste-stack) 以队列辅助分次粘贴。
[Paste Pinboards](https://pasteapp.io/help/organize-with-pinboards) 和
[Windows 剪贴板](https://support.microsoft.com/en-us/windows/apps/using-the-clipboard) 区分临时记录和长期保留的条目。

Voco 的场景是把同一段话发给多个人。复制后保留原文。
收下单句时，先阻止本次粘贴。连续收纳时跳过选区探测。
普通听写时，单按 Tab 收纳当前句。标注键独立录音和定位。
两种操作均不改变默认去向。标注不接管鼠标双击。
右键隐藏后，指针回到原位只唤出小篮子。单击才展示正文。
拖动小篮子或面板标题栏移位。拖动文字仍交给目标输入框。
按 [AppKit 鼠标事件](https://developer.apple.com/library/archive/documentation/Cocoa/Conceptual/EventOverview/HandlingMouseEvents/HandlingMouseEvents.html) 区分按下、拖动与松开。移动满 5 点后，松手只提交位置。
收纳篮最新在前。合并时最早在前，用空行分段并保留重复内容。
最近输入默认限于本次运行。用户可主动将任意一条收进篮子。
「通用」里的「退出后保留」同时控制最近输入和待重试录音。
同一句话只整理一次。历史与粘贴共用终稿，并保留识别原文。
搜索框和多选工具栏留在滚动区外。列表只保留复制和收纳图标，原文有差异时另显示「复制原文」。
搜索和多选时，把最新一条并回列表，避免重复。全选范围与结果数一致。改变搜索词时取消勾选。
导出只取勾选终稿。保存面板打开后，新听写不会进入本次导出。
保存成功后在窗口内显示路径。两端文案统一用「打开文件」和「打开所在文件夹」。
macOS 在访达中选中文件。Windows 的对应目标是文件资源管理器，原生操作尚未接入。
识别失败时，即使历史为空，也显示重试入口。
清空收纳篮与清空最近输入独立。确认清空与复制按钮位置错开。

参考 [Vercel Geist 灰阶](https://vercel.com/geist/colors) 的背景、边框与文字层级。
使用系统中文字体。选中键帽和开关在深浅主题下反转明度。
听写与收纳状态显示动作文字。应用自绘部分不靠颜色传递含义。

比较 [Screenrove 的安装窗口合集](https://screenrove.com/dmg)
中 Granola 的手绘指向、Raycast 的按键隐喻和 Pica 的网格。
Voco 用声波和折纸飞机连接两个真实拖放对象。
引导先描述相对位置，降低文件夹名称本地化的影响。
按 [Apple 磁盘映像说明](https://developer.apple.com/documentation/xcode/packaging-mac-software-for-distribution)
保留原生拖放流程。签名后仍需单独完成公证，才能验证在线分发。
