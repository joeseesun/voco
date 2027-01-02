# Native/Palette/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Info.plist 只注册面板输入源。键盘输入源由用户选择。
- trace.h 以请求编号关联两端的本机诊断。只记固定原因和状态。
- source.m 分开注册、启用和选择面板。按标识与类别核验，保留当前键盘。
- preferences.py 本机实验。enable 只追加第三方非键盘面板。rollback 只撤销本次新增偏好。
- transport.h 签名双方通过本机套接字交换单次提交。
- main.m IMK 按请求报告会话、客户端、选区、光标及写入状态。拒绝组字和过期请求。
- build.sh 按目标架构编译面板。独立模式另签名并生成注册工具。
- install.h 启动和菜单共用。校验面板身份和版本。注册失败时回滚文件。

实验命令为 `python3 Native/Palette/preferences.py <source路径> enable`。
仅在当前用户已安装签名面板时运行。保留原键盘。
主应用已启动时需重新打开，核对 `palette connected`。
此回执只验证通信。目标应用还需激活 IMK 会话。
若启用前已打开微信，出现 `session_inactive` 时请用户保存草稿并完全退出后重开。
核对 `insert_returned`，由用户确认文字上屏。
撤销时用 `rollback --backup <备份目录>` 替换 `enable`。
不改系统键盘列表。实验脚本不进安装包。

[PROTOCOL]: Update this header on change, then check AGENTS.md
