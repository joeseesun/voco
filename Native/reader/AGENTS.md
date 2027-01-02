# reader/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Cargo.toml 与 Cargo.lock 固定 Pokka CPU 推理版本。
- lib.rs 封装分词、音色与 24 kHz 采样。调用端提供缓冲区。
- pokka.json 固定 Mini Web 的文件路径和校验值。
- prepare.py 将本机朗读库与许可封装为 NeuTTS.bundle。从指定 Cargo 目录复制朗读库。从固定 wheel 生成 neutts.json 摘要。每个架构均打包 Pokka。仅本机可选 NeuTTS。离线升级包另带词典和音色。

[PROTOCOL]: Update this header on change, then check AGENTS.md
