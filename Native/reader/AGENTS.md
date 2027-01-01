# reader/
> L2 | Parent: [../AGENTS.md](../AGENTS.md)

- Cargo.toml 与 Cargo.lock 固定 Pokka CPU 推理版本。
- lib.rs 封装分词、音色与 24 kHz 采样。调用端提供缓冲区。
- pokka.json 固定 Mini Web 的文件路径和校验值。
- prepare.py 按架构打包 Pokka。Apple Silicon 默认加入 NeuTTS。

[PROTOCOL]: Update this header on change, then check AGENTS.md
