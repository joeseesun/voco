# Native/Palette/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Info.plist 只注册面板输入源。键盘输入源由用户选择。
- source.m 分开注册、启用和选择面板。按标识与类别核验，保留当前键盘。
- preferences.py 本机实验。enable 仅追加第三方非键盘面板，选中后启动。rollback 只撤销备份记录中的新增偏好。

实验命令为 `python3 Native/Palette/preferences.py <source路径> enable`。
仅在当前用户已安装签名面板时运行。保留原键盘。
主应用已启动时需重新打开，核对 `palette connected`。
撤销时用 `rollback --backup <备份目录>` 替换 `enable`。
不改系统键盘列表。实验脚本不进安装包。
- transport.h 签名双方通过本机套接字交换单次提交。
- main.m IMK 只接受当前会话。拒绝组字和过期请求。
- build.sh 按目标架构编译面板。独立模式另签名并生成注册工具。
- install.h 校验面板身份和版本。注册失败时回滚文件。

[PROTOCOL]: Update this header on change, then check AGENTS.md
