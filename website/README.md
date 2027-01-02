# Voco 官网

在本目录使用 Node.js 22 或更新版。构建只用标准库。
配置 VOCO_UMAMI_ID 后运行 `node build.mjs` 生成 dist。共享统计服务故障时使用 `node build.mjs --analytics-outage`。用 `python3 -m http.server 48179 -b 127.0.0.1 -d dist` 预览。
正式站点为 https://voco.qiaomu.ai/ 。Nginx 直接读取静态目录。

## 桌面端发版

在 [joeseesun/voco](https://github.com/joeseesun/voco/releases) 发布正式 Release。使用 v1.0.0 这样的版本标签。
签名与公证由桌面端发版流程完成。Linux 使用独立标签 linux-v1.1.6，不更改 GitHub Latest。各平台可分批上传，官网无需手工改版号。

| 平台 | 首选附件名示例 | 其他识别方式 |
| --- | --- | --- |
| Mac · Apple Silicon | Voco-1.0.0-macos-arm64.dmg | aarch64、Apple-Silicon，支持 PKG |
| Mac · Intel | Voco-1.0.0-macos-x86_64.dmg | x64、Intel，支持 PKG |
| Linux x86_64 | Voco-1.1.6-linux-x64.deb | 只匹配 Linux 标签的同版 DEB。便携版另见发布页。 |
| Windows | Voco-1.0.0-windows-x64.exe | 支持 MSI，ZIP 要带 windows 或 win 标记 |

- 安装包名称以 Voco 和分隔符开头。如带版本，须与标签一致。不要把未标架构的 Voco.dmg 当作两种 Mac 包。
- 只使用已上传的公开正式附件。跳过草稿、预发布、增量包、签名文件及不匹配的架构。
- 每个平台按数值版本分别选择。只发布一种架构时，其他平台沿用各自仍公开的正式包。未曾发布或全部撤回时显示暂未发布。
- 首次遇到附件时，按 GitHub 直链下载并计算 SHA-256。核对字节数及 GitHub 提供的摘要。相同附件不重复下载。build 字段记录 GitHub 附件 ID。
- 单个新包验证失败时保留该平台仍公开的已验包。其他平台独立更新。列表读取失败时不改官网。每次最多读取四页，每页 100 条。超过预算且仍缺平台时保留旧站并记录错误。
- 每五分钟检查。实际显示时间另计 GitHub 缓存和下载校验时间。网页、/release.json、/index.md 和 llms 文件同批切换。源码 release.json 只是本地预览初值。

## Mac 签名更新

标准包内置 Sparkle 2.10.1。版本与构建号都须递增。
公证并装订 DMG 后，运行以下命令。每种架构使用自己的旧版正式包。

```sh
python3 packaging/appcast.py arm64 "$ARM_DMG" "$NOTES" "$PREVIOUS_ARM_DMG"
python3 packaging/appcast.py x86_64 "$INTEL_DMG" "$NOTES" "$PREVIOUS_INTEL_DMG"
```

脚本从仓库根目录运行，使用钥匙串账户 ai.qiaomu.voco。
它逐文件核验还原结果和签名。旧版必须含相同公钥与更新地址。
仅在节省至少 10% 时附加差分。两个完整包必须保留。
上传两个 XML 和全部引用的差分到同一版草稿。
自 1.1.3 起，同步服务核对安装包和 XML 后一起发布。
清单固定在 /updates/macos-arm64.xml 与 /updates/macos-x86_64.xml。
发布后对比 GitHub 与官网清单原文，并执行 tests/updates.sh 验签。

## 运维

运行 `node --test sync.test.mjs` 测试匹配、回退和渲染。
使用独立的 Linux 系统账户 vocosync。将本目录源码放在服务指定的只读工作目录。
服务写入 /var/lib/voco-release-sync。站点根链接指向该目录的 current。previous 保留上次成功版本。
将同名 service 和 timer 装入 systemd。执行 `systemctl daemon-reload` 与 `systemctl enable --now voco-release-sync.timer`。
用 `systemctl start voco-release-sync.service` 立即检查。用 `journalctl -u voco-release-sync.service` 查看结果。
变更模板时，以服务账户指定 STATE_DIRECTORY 运行 `node sync.mjs --refresh --analytics-outage`。避免与定时器并发。
回滚时先停止定时器，待服务结束后将站点根链接原子切回上一代。保留 ACME 目录。
共享 Umami 恢复后登记独立网站 ID，配置 VOCO_UMAMI_ID 并移除故障参数，回查浏览器事件。

## 介绍片

首屏「看演示」按需播放《键盘今天能下班吗？》。
生产源目录中的 `media/voco-intro.mp4` 独立于 Git。
首次部署或迁移时保留此文件。同步源目录时禁止误删。
将 H.264、AAC 和前置 moov 的 MP4 原子替换到该位置。
执行上面的刷新命令。确认视频请求支持 206 分段读取。
本地预览直接使用官网视频。离线缓存不下载视频。

## 素材

1.1.5 的 28 段动图中，19 段使用内置教程，9 段使用设置步骤。
Mac 和 Windows 布局由同一份 Blood 代码离屏导出。Windows 图不代表 Windows 实机运行。
另两段实机录屏来自原站。更新版本时核对 features.mjs 和 capture.mjs 的映射。
在仓库根目录运行以下命令。需已准备 Blood 构建环境、ffmpeg、gifsicle、cwebp。
只使用合成数据，不操作桌面或麦克风。

```sh
bash Native/prepare.sh
work="$(mktemp -d)"
mkdir "$work/shots" "$work/frames"
VOCO_WEB_SHOTS=1 VOCO_SETTINGS_SHOTS="$work/shots" VOCO_TUTORIAL_FRAMES="$work/frames" \
  blood test --timeout 150 -k 离屏画面
node website/capture.mjs "$work/shots" "$work/frames"
node --test website/sync.test.mjs
```

三段口述示例按原生 voco_organize 输出核对。
media/serif.woff2 来源于 Noto Serif CJK SC Bold，使用 SIL OFL 1.1。
修改标题后，用 pyftsubset 对新版文稿重新生成所需字符。
