# .github/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- workflows/linux.yml 覆盖共享 Blood 主程序和 Linux 窗口唤醒桥。在独立目录验证 Linux 更新。在 Ubuntu 虚拟桌面验收听写。仅向同提交的 Linux 草稿暂存。
- ISSUE_TEMPLATE/bug.yml 收集版本、操作和脱敏的复现步骤。
- ISSUE_TEMPLATE/feature.yml 收集场景和期望行为。
- ISSUE_TEMPLATE/config.yml 关闭空白模板。
- workflows/windows.yml 监听语境判定头文件。监听 Native/agent 的变更。共享终稿校验变化时运行。按共享代码和 Windows 构建输入筛选推送。同分支新推送取消旧自动构建。手动构建独立完成全部测试。草稿只接受同一主干提交成功构建的完整包、增量包及摘要。
- workflows/intel.yml 仅向下载步骤传入草稿访问凭据，在 Intel Mac 验证签名、票据、架构和启动。

[PROTOCOL]: Update this header on change, then check AGENTS.md
