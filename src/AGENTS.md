# src/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

## 状态与消息

- main.blood 探测包内朗读库。装载双色字标、图标和配置，启动窗口与消息循环。
- asr.blood 隔离识别草稿与生效设置。保存凭据，按预设发起请求。
- types.blood 定义 AppState、Msg、写作设置、朗读密钥来源和编辑状态、朗读菜单游标和三种听写去向。
- shortcuts.blood 在 Trigger 和持久化名称间转换，过滤平台候选键。听写键优先于标注键。
- shelf.blood 读取收纳篮，按序增删，分发快照。
- update.blood 消费 Msg，保存设置，安排异步命令。分发恢复目录与朗读密钥操作。选择服务时收起菜单。
- learning.blood 读取本地词典。更新或忘记词对。手动替换规则优先。
- writing.blood 原子保存短语、项目词典与应用规则。按应用选择词表。分栏编辑旧词典，保存时保留纠错顺序。
- delivery.blood 恢复最近输入。用项目词典、个人词表和场景生成本地稿。按需请求长句精校。
- reading.blood 缺少 NeuTTS 时回退至 Pokka。保存后同步朗读键。分开试听与正式配置。按朗读、模型、识别顺序查找 DeepSeek 密钥。移除只作用于朗读。
- runtime.blood 分发探测结果和调用失败，核对末行警告。切换服务时重置密钥草稿。接收朗读键录入结果。轮询原生状态，同步显隐和输出模式。按会话回传识别、翻译和选区改写结果。
- bridge.blood 区分工具探测和听写请求。同步写作设置。封装组合键录入、朗读、词典写入、整理回传、录音重试、打开恢复目录、收纳入口偏好和识别会话编号。

## 设置视图

- settings.blood 侧栏顶部只显示衬线体 Voco 字标。绘制导航、收纳入口、权限和独立标注键的录音状态。
- ui_views.blood 共享调色板、字体和输入控件。区分示例和已填文字的颜色。侧栏和关于页共用字标。
- writing_views.blood 绘制翻译选项、折叠快捷键和写作工具。分列显示错词、正确写法和英文拼写。
- dictate.blood 在 Mac 显示左 Option 清屏提示。绘制原文复制、分平台重试说明、听写键、翻译键、默认去向与 Tab 单句收纳。
- general_views.blood 提供源码与许可入口。绘制本地整理、本地保存输入记录、通用与关于页。两平台开启保存后均显示「打开文件夹」。
- model_views.blood 展示 AI 服务与本机工具。按工具显示测试结果。按模型分组显示可用深度。思考深度只翻译标签。Windows 不展示依赖 Homebrew 或 Unix shell 的安装命令。
- voice_views.blood 按平台说明朗读入口。按凭据状态绘制识别表单。绘制自动学习、已学词条、组合键录入和朗读表单。生效方案与草稿分开展示。无改动时隐藏云端保存入口。
- reading_views.blood 绘制朗读密钥来源、更换与移除确认、服务商下拉菜单、等宽音色网格和分段语速。
- reading_views_tests.blood 用 Tape 核对密钥状态与取消、菜单键鼠操作、音色布局和语速消息。
- settings_tests.blood 用 FakeShell 和 Tape 核对左 Option 清屏提示、模型深度按钮、侧栏字标、项目词典布局、安装提示、历史按钮、恢复目录按钮、朗读键、凭据、识别表单和 Tab 提示。

## 数据与服务

- config.blood 清理已移除的工具配置。迁移旧版朗读键与朗读方案，读写收纳入口偏好。把旧标注去向迁回自动粘贴。
- presets.blood 定义服务、语言、23 款本机工具和音色预设。
- core.blood 供编辑器和听写共用词对解析及英文拼写检查。定义按住、点击、转写文本和原文与终稿配对的历史数据结构。
- local_asr.blood 按目标架构过滤运行库。发现本机模型，调用外部识别器。
- agents.blood 查找工具，构造参数，解析 agy 模型。区分登录、额度和模型错误。
- agent_settings.blood 按请求编号接收模型列表与测试结果。选择完整模型时清除旧深度。
- services.blood 解析语言模型响应，拼接识别和朗读地址。

[PROTOCOL]: Update this header on change, then check AGENTS.md
