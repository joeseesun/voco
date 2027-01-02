# Native/agent/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Cargo.toml 分别构建命令行与本机传输库。两端都静态链接传输库。
- Cargo.lock 固定传输、JSON 和内容编号依赖。更新时复核 Notices/Agent.txt。
- main.rs MCP 默认读写，支持显式只读。帮助指向模型与连接。解析参数和标准输入。按应用版本显示帮助。生成客户端配置。
- mcp.rs 处理 stdio JSON-RPC。发现和调用执行相同的写入限制。
- tools.rs 连接失败时提示授权入口。定义工具参数。筛选最近输入。汇总候选数量。
- wire.rs Linux 使用 XDG 配置目录。定义用户目录内的套接字和单次连接的消息长度上限。
- server.rs 用 Mac 文件锁或 Windows 独占句柄保护监听路径。后台线程串行转交请求。Blood 主线程核验授权。

[PROTOCOL]: Update this header on change, then check AGENTS.md
