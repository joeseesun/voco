# tests/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- reading.m 核对组合键录入、按下和松开拦截、选文与终稿、播放导航、取消及九种协议。
- voices.m 调用包内离线引擎，验证中英文和混排音频。
- voices.sh 加载应用签名库，保存合成样本到 build/samples。
- writing.m 用合成事件检查完整口令、应用覆盖、切换语言、重试、复制和失效范围。
- shelf.sh 在临时目录编译。分进程运行设置窗口、写作和收纳测试。
- shelf.m 验证工具测试不取消听写，拒绝非零退出时的残缺输出。核对设置窗口启闭和浮窗隔离。提供私有粘贴板，验证倒排、合并、拖出和预览。分发朗读和标注编辑测试。
- shelf_edge.m 用菜单和显示器坐标检查隐藏、唤出和避让拖动。
- asr.m 用合成 WAV 和 HTTP 响应核对四种协议，不使用网络。
- learning.m 检查原输入框片段、双击纠错、忽略取消、词典权限和下次标注复用。
- delivery.m 核对恢复目录入口。使用合成 WAV 和私有剪贴板验证改口、超时、重启、重试、队列扩容和连续粘贴。
- annotations.m 验证旧组合键放行、移动指针、选区改写、单按 Tab 收纳和独立标注。验证置顶图片与箭头的前后顺序。验证菜单移除、左 Option 连按清屏、超时单按与组合键隔离。向测试窗口发送双击和键盘事件。验证光标、组字、撤销、换行、保存和取消。

设置 VOCO_WRITE_SHOTS 后，导出翻译录音与明暗预览。
设置 VOCO_READ_SNAPSHOTS 后，测试导出菜单图标与两种主题的浮窗。
设置 VOCO_SNAPSHOTS 后，测试只截取测试窗口。
此目录不进入应用包。

[PROTOCOL]: Update this header on change, then check AGENTS.md
