# website/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- features.mjs 标明 ASR 入口和本机读写权限。提供七组功能、对应素材与锚点。网页和 Markdown 共用文案。
- capture.mjs 将 Blood 离屏帧编码成双平台 WebP 和 Mac GIF。
- index.html 预留增量升级入口。定义单页布局、顶栏、介绍片和放大窗口。构建时填入正文。
- site.css 定义宋体标题、四种安装包的响应式布局及减弱动态效果。
- site.js 按需播放介绍片。按可见范围播放动图。切换静帧和双平台截图。支持原图与分组定位。只读查询版本。不请求麦克风。
- sw.js 缓存离线页面和截图。只缓存看过的 GIF。版本清单走网络。
- release.json 只定义平台初值和发现入口。正式清单由同步服务生成。
- github.mjs 按标签隔离 Linux 安装包。单独校验 Windows 增量包并展示入口和摘要。按架构查找正式附件。复用已验摘要，校验新下载。
- sync.mjs 对比已发布清单。变更时生成静态站并原子切换。
- sync.test.mjs 核对 Linux 独立发布和撤回。校验图文目录、锚点、动图和静帧。核对 1.1.6 下载链接与未签名提示。覆盖换键说明随版本回退。核对选中改写说明。隔离测试三端同版、错包、补传、撤回及部分失败。
- voco-release-sync.service 以独立账户运行单次同步。
- voco-release-sync.timer 每五分钟触发同步服务。
- build.mjs 说明 Linux 转写、朗读与桌面差异。标明 Windows 1.1.1 至 1.1.6 未签名。按架构版本展示标注键。按 Windows 版本显示选中改写等快捷键和离线模型。网页与文本下载入口共用签名提示。离线缓存排除介绍片。根据同一清单渲染首页、发布清单和站点发现文件。
- http.conf 提供域名验证和 HTTPS 跳转。
- https.conf 提供静态站、缓存策略和 Markdown 协商。
- DESIGN.md 记录版式和交互取舍。
- README.md 说明构建、发布和回滚。
- .gitignore 排除生成物与本地上线记录。
- [media](media/AGENTS.md) 提供插画、实机素材、字库及品牌资源。

- updates/ 由 sync.mjs 在发布时生成。按架构保留 GitHub 清单原文。

[PROTOCOL]: Update this header on change, then check AGENTS.md
