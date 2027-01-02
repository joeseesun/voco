# [INPUT]: 使用已编译原生桥的 Blood 工程与隔离用户目录。
# [OUTPUT]: 隔离验证自动和手动词对落盘与重启替换。进程一从录音条切换场景。进程二读取同一份写作设置。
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
        for case in ["应用场景跨进程", "词对跨进程"]:
            subprocess.run(["blood", "test", "--offline", "-k", case,
                            "--engine", "native", "--timeout", "70"], env=env, check=True)
    pairs = json.loads((support / "dictionary.json").read_text())["entries"]
    assert {(p["wrong"], p["right"], p["manual"]) for p in pairs} == {
        ("乔母", "乔木", True), ("维可", "Voco", False)}
    print("OK: automatic and manual corrections survive restart")
    data = json.loads((support / "writing.json").read_text())
    assert [(r["value"], r["scene"]) for r in data["rules"]] == [
        ("demo.talk", "code"), ("demo.mail", "writing")]
    print("OK: application scenes and model choices survive restart")
