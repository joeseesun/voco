# tests/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- integration.py 在临时仓库核对漏合归档、等效补丁、未提交文件和日用包来源。
- ready_click.m 模拟微信窗口、选择范围与面板。验证误点、取消和剪贴板恢复。
- palette.sh 接受签名面板路径时加测安装，不注册输入源。
- palette_install.m 用临时目录核对安装和回滚。可传入较新面板验证升级。
- palette.m 核验日志编号、拒绝原因与正文隔离。在离屏文本视图核对插入、焦点、组字和按键放行。
- windows.cpp 检查删除最新记录后保留失败录音。验证更新验签和安装目录。在独立进程验证标注、工具参数、剪贴板版本、TinyASR、Whisper 下载校验和推理、SenseVoice 中英文识别、输入焦点、凭据、收纳与恢复。
- install-windows.ps1 在隔离桌面验证旧版升级和完整安装逐文件一致。按进程验证安装、初始配置、后台启动、二次唤起和卸载。
- reading.m 校验旧按钮失效和辅助功能名称。 核对组合键录入、按下和松开拦截、选文与终稿、播放导航、取消及九种协议。
- voices.m 验证两款离线引擎的中英文和混排音频。验证 GitHub 主源、校验失败换源与取消。隔离测试旧版权重、损坏修复和断网复用。设置 VOCO_TEST_NEUTTS_DOWNLOAD 后验证一次整包下载。
- voices.sh 加载应用签名库，保存合成样本到 build/samples。
- writing.m 用合成事件检查完整口令、应用覆盖、切换语言、重试、复制和失效范围。
- export_notice.m 实写两种文件。验证打开、定位、关闭与失效提示。
- history_export.m 验证 Markdown 换行。用 PDFKit 核对跨页行序。
- runtime.m 验证右 Option 字幕、离屏恢复、双屏坐标与预览隔离。测试录音缓冲和外部进程。模拟 HTTP 并发。验证进度合并、剪贴板版本和离屏交互。
- shelf.sh VOCO_RECOVERY_OFFSCREEN=1 只运行恢复目录测试。拒绝未知离屏参数。VOCO_CLICK_OFFSCREEN=1 仅测单击。VOCO_RUNTIME_OFFSCREEN=1 运行离屏集成测试。 在临时目录链接 ScreenCaptureKit 和 PDFKit。支持单独运行离屏截图测试。分进程运行设置窗口、写作和收纳测试。VOCO_SHELF_OFFSCREEN=1 隔离位置偏好，测试入口、列表和设置快捷键。
- shelf.m 单独分发离屏恢复测试。验证菜单与篮子打开设置、失焦放行和长按去重。在设置测试中执行终稿导出检查。隔离收纳位置偏好。拦截单条与整篮拖放载荷，核对剪贴板不变。检查音频资源、音量和静音。验证工具测试不取消听写，拒绝非零退出时的残缺输出。核对设置窗口启闭和浮窗隔离。提供私有粘贴板，验证倒排、合并、拖出和开合动效。分发朗读和标注编辑测试。
- shelf_list.m 用私有粘贴板核对千条倒排、滚动复用、长句、置顶、旧操作失效和连续开合。VOCO_SHELF_RENDER 指定离屏明暗截图目录。
- shelf_edge.m 先检查真实面板的隐藏策略，再验证 Tab 事件、落盘反馈、减弱动态效果和入口遮挡恢复。分发鼠标事件。核对跨屏收起、换位复用和按下期间收到新条目。验证单击、跨屏移位、位置恢复、右键隐藏和原位唤出。离屏拦截弹窗，在各屏验证常显和自动隐藏下连续换位。核对中段 50% 和 36 点宽度、顶部与底部避让、拖动与原位恢复、悬停、右键和 Control 点按。
- sensevoice.sh 在独立临时目录链接本机识别引擎。
- sensevoice.m 模拟断网、取消、损坏和换源。验证升级复用与真实 WAV 转写。
- asr.m 用合成 WAV 和 HTTP 响应核对四种协议，不使用网络。
- learning.m 检查原输入框片段、双击纠错、忽略取消、词典权限和下次标注复用。
- delivery.m 检查部分删除后的磁盘内容和待重试录音。验证目录权限变化后停止写入。 核对恢复目录入口。使用合成 WAV 和私有剪贴板验证改口、超时、重启、重试、队列扩容和连续粘贴。
- annotation_shot.m 设置 VOCO_SHOT_OFFSCREEN=1。验证连按、长按、改键、跨屏合成和私有剪贴板冲突。
- annotations.m 脱离真实窗口验证标注键。 验证旧组合键放行、移动指针、选区改写、单按 Tab 收纳和独立标注。验证置顶图片与箭头的前后顺序。验证菜单移除、左 Option 连按清屏、超时单按与组合键隔离。向测试窗口发送双击和键盘事件。验证光标、组字、撤销、换行、保存和取消。

设置 VOCO_WRITE_SHOTS 后，导出翻译录音与明暗预览。
设置 VOCO_READ_SNAPSHOTS 后，测试导出菜单图标与两种主题的浮窗。
设置 VOCO_SNAPSHOTS 后，测试只截取测试窗口。
此目录不进入应用包。

- updates.sh 在隔离的临时应用中安装测试框架。
- updates.m 检查 Sparkle 清单签名和忙时重启，不请求安装。

[PROTOCOL]: Update this header on change, then check AGENTS.md
