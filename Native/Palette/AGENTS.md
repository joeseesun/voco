# Native/Palette/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Info.plist 只注册面板输入源。键盘输入源由用户选择。
- source.m 按标识和类别核验输入源。注册前后核对键盘。
- transport.h 签名双方通过本机套接字交换单次提交。
- main.m IMK 只接受当前会话。拒绝组字和过期请求。
- build.sh 编译独立输入法与本机注册工具。校验签名。

[PROTOCOL]: Update this header on change, then check AGENTS.md
