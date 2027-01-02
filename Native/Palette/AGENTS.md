# Native/Palette/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Info.plist 只注册面板输入源。键盘输入源由用户选择。
- source.m 按标识和类别核验输入源。注册前后核对键盘。
- trace.h 以请求编号关联两端的本机诊断。只记固定原因和状态。
- transport.h 签名双方通过本机套接字交换单次提交。
- main.m IMK 按请求报告会话、客户端、选区、光标及写入状态。拒绝组字和过期请求。
- build.sh 按目标架构编译面板。独立模式另签名并生成注册工具。
- install.h 校验面板身份和版本。注册失败时回滚文件。

[PROTOCOL]: Update this header on change, then check AGENTS.md
