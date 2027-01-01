# [INPUT]: 使用仓库固定的 Silero 模型和 ONNX 图结构。
# [OUTPUT]: 导出 TinyASR 实际读取的 16 kHz 分支，保持权重原值。
# [POS]: 只在构建时运行。模型变更时先复核输入和分支。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
# /// script
# requires-python = ">=3.10,<3.14"
# dependencies = ["onnx==1.19.1"]
# ///
import hashlib
from pathlib import Path
import sys

import onnx

source = Path(sys.argv[1]).read_bytes()
if hashlib.sha256(source).hexdigest() != "f6f4407b41e05e277e7f5cfd9b9ae957b1dfe763c6076a934734c0b448e09b31":
    raise ValueError("Silero 模型已变化，请复核 16 kHz 分支")
model = onnx.load_from_string(source)
graph = model.graph
branch = next(a.g for a in graph.node[-1].attribute if a.name == "then_branch")
branch.input.extend(i for i in graph.input if i.name != "sr")
graph.CopyFrom(branch)
onnx.checker.check_model(model)
onnx.save(model, sys.argv[2])
