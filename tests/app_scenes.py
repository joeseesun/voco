# [INPUT]: 使用已编译原生桥的 Blood 工程与隔离用户目录。
# [OUTPUT]: 进程一从录音条切换场景。进程二读取同一份写作设置。
# [POS]: 不启动桌面或麦克风。用磁盘内容复核进程断言。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
import json
import os
from pathlib import Path
import subprocess
import tempfile

with tempfile.TemporaryDirectory(prefix="voco-scene-", dir="/tmp") as tmp:
    support = Path(tmp) / "Library/Application Support/Voco"
    support.mkdir(parents=True)
    env = dict(os.environ, HOME=tmp, CFFIXED_USER_HOME=tmp, VOCO_RULE_TEST_HOME=tmp,
               XDG_CACHE_HOME=os.environ.get("XDG_CACHE_HOME", str(Path.home() / ".cache")),
               BLOOD_NO_VERDICT_CACHE="1")
    env.pop("LOCALAPPDATA", None)
    env.setdefault("BLOOD_PKG_CACHE", str(Path(env["XDG_CACHE_HOME"]) / "blood/v1/pkgs"))
    for phase in ["save", "read"]:
        env["VOCO_RULE_TEST_PHASE"] = phase
        subprocess.run(["blood", "test", "--offline", "-k", "应用场景跨进程",
                        "--engine", "native", "--timeout", "70"], env=env, check=True)
    data = json.loads((support / "writing.json").read_text())
    assert [(r["value"], r["scene"]) for r in data["rules"]] == [
        ("demo.talk", "code"), ("demo.mail", "writing")]
    print("OK: application scenes and model choices survive restart")
